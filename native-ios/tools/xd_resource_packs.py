"""固定版のXD追加モデル・ポケスポット向けの依存を限定する。"""

PACK_FUNCTIONS = frozenset('colo_pack_model colo_pokespot_field colo_pokespot_people_group colo_pokespot_pick'.split())
PACK_CALLBACKS = frozenset('''
    GSmodelEnableColorSwap GSmodelEnableModulation GSresGetResource
    esabaGetPokemonID esabaGetPokemonIsRare esabaGetPokemonRnd pokemonGetAnnonKatati
    floorGetCurrentGroupID floorReadCharacter peopleGetHumanID peopleReadObject peopleSetDisp peopleSetMotion
    colo_fsys_forget
'''.split())
PACK_POINTER_ADAPTERS = frozenset(('GSmodelEnableColorSwap', 'GSmodelEnableModulation', 'GSresGetResource',
                                   'esabaGetPokemonIsRare', 'peopleReadObject', 'peopleSetMotion'))

PACK_UNITS = {
    'xd/packs.c': (
        {'orre_rules_pack_model', 'colo_pack_form_model', 'colo_pokemon_packs_init', 'colo_pokemon_packs_open',
         'colo_pokemon_packs_species', 'colo_pokemon_packs_generation_species', 'colo_xd_packs_frame', 'colo_xd_move_row'},
        {'bcmp', 'calloc', 'colo_disc_add_file', 'colo_disc_overlay', 'colo_disc_read', 'colo_disc_rebuild',
         'colo_evolutions_load', 'colo_evolutions_sync', 'colo_fst_entry', 'colo_fst_find', 'colo_fst_name',
         'colo_log', 'colo_mechanics_load', 'colo_mechanics_sync', 'colo_move_doc_bytes', 'colo_move_docs_fit',
         'colo_pack_looks_add', 'colo_pack_looks_handle', 'colo_pack_looks_model', 'colo_pack_looks_open',
         'colo_pack_looks_read', 'colo_pack_model_hold_tracks', 'colo_pokespot_init', 'colo_pokespot_people_archive',
         'colo_xd_cries_archive', 'colo_xd_cries_init', 'colo_xd_cries_load', 'colo_xd_cries_sync',
         'colo_xd_cry_voice', 'colo_xd_evolution', 'colo_xd_move', 'colo_xd_species', 'fclose', 'fopen', 'fread',
         'free', 'fseek', 'ftell', 'getenv', 'malloc', 'realloc', 'snprintf', 'memcpy', 'memset', 'memcmp', '__memcpy_chk',
         'orre_rules_GSmsgOpen', 'orre_rules_low_alloc', 'orre_rules_online_memory', 'orre_rules_read8',
         'orre_rules_read16', 'orre_rules_read32', 'orre_rules_write8', 'orre_rules_write16', 'orre_rules_write32'},
        {'colo_pack_model': 'orre_rules_pack_model', 'GSmsgOpen': 'orre_rules_GSmsgOpen'},
    ),
    'xd/pokespot.c': (
        (PACK_FUNCTIONS - {'colo_pack_model'}) | {'colo_pokespot_init', 'colo_pokespot_people_archive'},
        {'HSD_Rand', 'bcmp', 'calloc', 'colo_disc_add_space', 'colo_disc_fill', 'colo_disc_read', 'colo_fst_entry',
         'colo_fst_find', 'colo_fsys_forget', 'colo_log', 'colo_pokemon_packs_generation_species',
         'colo_pokemon_packs_open', 'colo_pokemon_packs_species', 'esabaGetPokemonID', 'esabaGetPokemonRnd',
         'floorGetCurrentGroupID', 'floorReadCharacter', 'free', 'getenv', 'malloc', 'peopleGetHumanID',
         'peopleSetDisp', 'pokemonGetAnnonKatati', 'snprintf', 'strncmp', 'strnlen', 'memcmp', 'memcpy', 'memset',
         '__memcpy_chk', 'orre_rules_pack_model', 'orre_rules_low_alloc',
         'orre_rules_read16', 'orre_rules_read32', 'orre_rules_read8', 'orre_rules_write8'} |
        {'orre_rules_' + name for name in PACK_POINTER_ADAPTERS},
        {'colo_pack_model': 'orre_rules_pack_model', **{name: 'orre_rules_' + name for name in PACK_POINTER_ADAPTERS}},
    ),
    'packlooks.c': (
        {'colo_pack_looks_read', 'colo_pack_looks_add', 'colo_pack_looks_handle', 'colo_pack_looks_open',
         'colo_pack_looks_model'},
        {'calloc', 'colo_disc_add_file', 'colo_disc_rebuild', 'colo_log', 'free', 'memcpy', 'snprintf'}, {},
    ),
    'packanims.c': (
        {'colo_pack_model_hold_tracks'}, {'bcmp', 'calloc', 'free', 'malloc', 'memcmp', 'memcpy', 'memset', 'realloc'}, {},
    ),
    'xd/cries.c': (
        {'colo_xd_cries_load', 'colo_xd_cries_init', 'colo_xd_cries_archive', 'colo_xd_cries_sync', 'colo_xd_cry_voice'},
        {'calloc', 'colo_disc_add_file', 'colo_log', 'colo_xd_species', 'free', 'malloc', 'memcpy', 'memset', 'snprintf',
         'orre_rules_low_alloc', 'orre_rules_online_memory', 'orre_rules_read8', 'orre_rules_read32',
         'orre_rules_write8', 'orre_rules_write16', 'orre_rules_write32'}, {},
    ),
    'evolutions.c': (
        {'colo_evolutions_load', 'colo_evolutions_sync', 'colo_xd_evolution'},
        {'bcmp', 'colo_log', 'colo_xd_species', 'colo_xd_move', 'malloc', 'memcpy', 'memcmp', 'orre_rules_online_memory',
         'orre_rules_read32'}, {},
    ),
    'movedocs.c': (
        {'colo_move_doc_bytes', 'colo_move_docs_fit'},
        {'GSmsgGetRect', 'colo_log', 'getenv', 'strcmp', 'memcpy', '__memcpy_chk', 'orre_rules_GSmsgGetGSchar', 'orre_rules_online_memory',
         'orre_rules_read16', 'orre_rules_read32', 'orre_rules_write16', 'orre_rules_write32'},
        {'GSmsgGetGSchar': 'orre_rules_GSmsgGetGSchar'},
    ),
}

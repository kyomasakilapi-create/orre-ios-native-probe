"""固定版の対戦ロビー、協力参加と再生の入口を選ぶ。"""
from xd_player import TRAINER_ADAPTERS

ONLINE_FUNCTIONS = frozenset('''
    colo_online_title colo_online_wanted colo_online_enabled colo_online_effect_roll_le
    colo_online_colosseum_turn_end colo_online_weight colo_online_own_menus colo_online_hides_hp
    colo_online_build_teams colo_online_battle_timer_start
    colo_online_versus colo_online_rule
    colo_online_hp_numbers colo_online_battle_time_left colo_online_time_out_draw
    colo_online_battle_time_up colo_online_choice_timer_init colo_online_choice_over colo_online_choice_left
    colo_online_closes_menu colo_online_screens colo_online_result colo_online_pick colo_online_pick_frame
    colo_online_status_given colo_online_counts_status
    colo_online_action_local colo_online_action_remote colo_online_irekae_local colo_online_irekae_remote
    colo_online_note_action colo_online_note_waza colo_online_results
'''.split())

ACTION_ENTRY_POINTS = frozenset('''
    colo_online_action_local colo_online_action_remote colo_online_irekae_local colo_online_irekae_remote
    colo_online_note_action colo_online_note_waza
'''.split())
ACTION_CALLBACKS = frozenset('''
    fightFloorSetTuusinErrorFightResult fightOutPokemonCheckFightActionSelect fightOutPokemonCreateFightAction
    fightOutPokemonCreateFightActionAttackWaza fightOutPokemonInitFightActionBuff fightPokemonCheckFightOut
    fightPokemon_GetEntryId fightTrainerCheckFightPokemonFightOut fightTrainer_GetFightPokemonPtr
    winMsgCloseFight winMsgOpenFightNoWait
'''.split())
DIGEST_CALLBACKS = frozenset('''
    fightFloorGetKaisuuJoutaiDataId fightFloorGetNowTenkouDataId fightFloorIsJoutaiDataId
    fightOutPokemonGetIdBuffJoutaiDataId fightOutPokemonGetKaisuuJoutaiDataId
    fightOutPokemonGetNowKaisuuJoutaiDataId fightSideGetKaisuuJoutaiDataId pokemonGetCountAsJoutaiDataId
    pokemonGetJoutaiDataId pokemonGetKaisuuJoutaiDataId pokemonGetNowKaisuuJoutaiDataId
'''.split())

ONLINE_CALLBACKS = frozenset('''
    GSthreadSwitch GSthreadGetCurrentThread savedataGetStatus savedataCreate floorLink
    menuColosseumBattle menuTitleBattlePreReadCheck
    GSfloorPush menuCBBios_InitTrainerFromHero fightTrainerDB_GetKindDataId menuCB_InitBattle
    toolentryTaisenInitPokemonOrder toolentryTaisenSetEtnryPokemonOrder toolentryTaisenEntryPokemon
    fightEncountDataBiosGetFightKind fightEncountDataBiosGetPtr menuCBBios_LockContext menuColosseumBattleExit
    floorSetFadeScript floorWaitForChange menuTopOpenFlashBack menuCB_FlashStart soundOpenPlay winMsgOpen
    heroCreate gamedataGetStatus pokemonCreate pokemonResetBasisStatus heroAddPokemon pokemonCreateRndFit
    heroCatchPokemon pokemonWazaInit pokemonWazaCreate fightKindDataBiosGetPtr
    GSsndPlay toolentryTaisengetEtnryPokemonOrderNum toolentryTaisenGetEtnryPokemonOrder
    GSinputButtonsChanged GSinputButtonsPressed
'''.split()) | ACTION_CALLBACKS | DIGEST_CALLBACKS

PARTY_CALLBACKS = frozenset(('pokemonGetStatus', 'pokemonSetStatus', 'pokemonWazaInit', 'pokemonWazaCreate'))
VERSUS_ADAPTERS = PARTY_CALLBACKS | frozenset('''
    GSfloorPush GSmsgGetGSchar menuCBBios_InitTrainerFromHero fightTrainerDB_GetKindDataId menuCB_InitBattle
    fightEncountDataBiosGetFightKind fightEncountDataBiosGetPtr menuCB_FlashStart winMsgOpen heroCreate
    gamedataGetStatus pokemonCreate pokemonResetBasisStatus heroAddPokemon pokemonCreateRndFit heroCatchPokemon
    fightKindDataBiosGetPtr
    fightFloorGetFightOutPokemonPtrToFightTrainerPtr fightFloorGetValidFightSidePtr fightSideGetValidFightTrainerPtr
    fightPokemonGetPokemonPtr fightOutPokemonGetPokemonPtr fightTargetGetPtrAsNowFightType fightOutPokemonGetUseWazaDataId
'''.split())

STATUS_ADAPTERS = {'colo_online_status_given': 'orre_rules_online_status_given',
                   'colo_online_counts_status': 'orre_rules_online_counts_status'}
ACTION_ADAPTERS = {name: 'orre_rules_' + name for name in ACTION_ENTRY_POINTS | ACTION_CALLBACKS |
                   {'GSmsgOpen', 'fightTargetGetTragetPtrToRelativeHostSideFightTargetId',
                    'fightTrainerGetValidFightOutPokemonPtr'}}
ACTION_ADAPTERS['fightSeqSelectDefensePokemonPtr'] = 'orre_rules_online_select_defender'
DIGEST_ADAPTERS = {name: 'orre_rules_' + name for name in DIGEST_CALLBACKS |
                   {'pokemonGetStatus', 'fightFloorGetValidFightSidePtr', 'fightSideGetValidFightTrainerPtr',
                    'fightTrainerGetValidFightOutPokemonPtr', 'fightTrainer_GetFightPokemonPtr',
                    'fightPokemonGetPokemonPtr', 'fightOutPokemonIsJoutaiDataId',
                    'fightOutPokemonGetJoutaiMigawariHp', 'fightSideIsJoutaiDataId', 'fightSideGetCountAsJoutaiDataId'}}
DIGEST_ADAPTERS.update({name: 'orre_rules_digest_' + name for name in (
    'fightFloorGetNowKaisuuJoutaiDataId', 'fightFloorGetNowTenkouDataId',
    'fightOutPokemonGetCountAsJoutaiDataId', 'fightSideGetNowKaisuuJoutaiDataId')})

ONLINE_UNITS = {
    'xd/online.c': ((ONLINE_FUNCTIONS - {'colo_online_title', 'colo_online_rule', 'colo_online_hp_numbers'} -
                     STATUS_ADAPTERS.keys() - ACTION_ENTRY_POINTS) |
                    {'orre_rules_online_title', 'orre_rules_online_rule', 'orre_rules_online_rand',
                     'orre_rules_online_team_rand', 'orre_rules_online_hp_numbers', 'colo_online_pick_cursor'} |
                    set(STATUS_ADAPTERS.values()) | {ACTION_ADAPTERS[n] for n in ACTION_ENTRY_POINTS} |
                    {'orre_rules_trainer_model', 'orre_rules_trainer_sequence', 'colo_hd_models_open', 'colo_xd_serve_pkx'}, '''
        GSinputButtonsChanged GSinputButtonsPressed GSthreadSwitch __error __memcpy_chk _exit atoi bcmp
        colo_cross_make colo_cross_member colo_digest_log colo_digest_make colo_digest_parse
        colo_fatal colo_gen4_rules colo_log colo_rules_item colo_rules_move colo_rules_species
        colo_disc_read colo_disc_rebuild colo_fst_count colo_fst_entry colo_fst_name colo_language_open
        colo_coop_partner_hero colo_xd_item colo_xd_move colo_xd_species colo_xd_player_model colo_xd_player_open
        colo_netcoop_battle_begin colo_netcoop_guest colo_netcoop_irekae colo_netcoop_irekae_local
        colo_netcoop_note colo_netcoop_rand colo_netcoop_title
        colo_replay_hooks colo_replay_line colo_replay_turn colo_time_ticks
        floorSetFadeScript floorWaitForChange
        menuCBBios_LockContext menuColosseumBattleExit menuTopOpenFlashBack soundOpenPlay GSsndPlay
        toolentryTaisenInitPokemonOrder toolentryTaisenSetEtnryPokemonOrder toolentryTaisenEntryPokemon
        toolentryTaisengetEtnryPokemonOrderNum toolentryTaisenGetEtnryPokemonOrder
        calloc connect fclose fflush fgets fopen fread free fseek ftell getenv ioctl malloc memcmp memcpy
        menuColosseumBattle menuTitleBattlePreReadCheck
        orre_rules_low_alloc orre_rules_online_create_save orre_rules_online_describe_code
        orre_rules_online_is_code orre_rules_online_item_data orre_rules_online_memory
        orre_rules_read8 orre_rules_read16 orre_rules_read32
        orre_rules_write8 orre_rules_write16 orre_rules_write32 recv send setsockopt snprintf socket sscanf strchr
        strcmp strcspn strlen strncmp strstr strtol vsnprintf
    ''' + ' '.join(sorted({'orre_rules_' + n for n in VERSUS_ADAPTERS} | set(ACTION_ADAPTERS.values()) |
                         set(TRAINER_ADAPTERS.values()))), {
        **{name: 'orre_rules_' + name for name in VERSUS_ADAPTERS},
        **STATUS_ADAPTERS,
        **ACTION_ADAPTERS,
        **TRAINER_ADAPTERS,
        'savedataCreate': 'orre_rules_online_create_save',
        'itemDataBiosGetPtr': 'orre_rules_online_item_data',
        'colo_online_title': 'orre_rules_online_title',
        'colo_online_rule': 'orre_rules_online_rule',
        'colo_online_hp_numbers': 'orre_rules_online_hp_numbers',
        'colo_online_rand': 'orre_rules_online_rand',
        'colo_online_team_rand': 'orre_rules_online_team_rand',
        'colo_is_code': 'orre_rules_online_is_code',
        'colo_describe_code': 'orre_rules_online_describe_code',
    }),
    'netcoop.c': ({'colo_netcoop_guest', 'colo_netcoop_title', 'colo_netcoop_rand', 'colo_netcoop_battle_begin',
                   'colo_netcoop_note', 'colo_netcoop_irekae', 'colo_netcoop_irekae_local'}, '''
        GSthreadSwitch GXPC_ExtOverlaySet VIGetRetraceCount __memcpy_chk calloc colo_exp_all_rules_changed
        colo_log colo_randomizer_rules_changed colo_randomizer_species colo_shiny_rules_changed
        floorLink free getenv malloc memcpy mp_clock_ms mp_config_from_env mp_link mp_link_message
        mp_local_slot mp_players mp_poll_event mp_send mp_start orre_rules_coop_create_save orre_rules_coop_current_thread
        orre_rules_online_memory orre_rules_online_savedata_status realloc setenv snprintf strchr
        strcmp strtok strtoul unsetenv
    ''', {
        'savedataCreate': 'orre_rules_coop_create_save',
        'savedataGetStatus': 'orre_rules_online_savedata_status',
        'GSthreadGetCurrentThread': 'orre_rules_coop_current_thread',
    }),
    'randomizer.c': ({'colo_randomizer_species', 'colo_randomizer_rules_changed',
                      'orre_rules_colo_randomizer_xd_pack', 'orre_rules_colo_randomizer_xd_unpack'}, '''
        colo_xd_player_pack colo_xd_player_unpack colo_xd_shadow_pack colo_xd_shadow_unpack memcpy memset
        orre_rules_online_memory orre_rules_online_savedata_status orre_rules_read8 orre_rules_read32
    ''', {
        'savedataGetStatus': 'orre_rules_online_savedata_status',
        'colo_randomizer_xd_pack': 'orre_rules_colo_randomizer_xd_pack',
        'colo_randomizer_xd_unpack': 'orre_rules_colo_randomizer_xd_unpack',
    }),
    'shiny.c': ({'colo_shiny_rules_changed', 'colo_xd_shadow_rare', 'colo_xd_shiny_check'}, '''
        colo_log colo_cheat colo_online_enabled colo_shadowtrade_received getenv strcmp bcmp darkPokemonBiosGetRnd
        orre_rules_online_savedata_status orre_rules_heroGetStatus
    ''', {'savedataGetStatus': 'orre_rules_online_savedata_status', 'heroGetStatus': 'orre_rules_heroGetStatus'}),
    'replay.c': ({'colo_replay_hooks', 'colo_replay_line', 'colo_replay_turn'}, '''
        GXPC_ExtOverlaySet _exit colo_log colo_time_ticks fflush snprintf sscanf strcmp strncmp
    ''', {}),
    'onlinedigest.c': ({'colo_digest_make', 'colo_digest_parse', 'colo_digest_log'},
                       'colo_log colo_rules_item colo_rules_move colo_rules_species sscanf strcspn strstr vsnprintf ' +
                       ' '.join(sorted(DIGEST_ADAPTERS.values())), DIGEST_ADAPTERS),
    'crossplay.c': ({'colo_cross_member', 'colo_cross_make'}, '''
        colo_gen4_rules colo_log colo_xd_species memcpy memset_pattern16 orre_rules_write16
    ''' + ' '.join('orre_rules_' + n for n in sorted(PARTY_CALLBACKS)),
     {name: 'orre_rules_' + name for name in PARTY_CALLBACKS}),
}

"""固定版の対戦ロビー、協力参加と再生の入口を選ぶ。"""

ONLINE_FUNCTIONS = frozenset('''
    colo_online_title colo_online_wanted colo_online_enabled colo_online_effect_roll_le
    colo_online_colosseum_turn_end colo_online_weight colo_online_own_menus colo_online_hides_hp
    colo_online_build_teams colo_online_battle_timer_start
'''.split())

ONLINE_CALLBACKS = frozenset('''
    GSthreadSwitch GSthreadGetCurrentThread savedataGetStatus savedataCreate floorLink
    menuColosseumBattle menuTitleBattlePreReadCheck
'''.split())

ONLINE_UNITS = {
    'xd/online.c': ((ONLINE_FUNCTIONS - {'colo_online_title'}) |
                    {'orre_rules_online_title', 'orre_rules_online_rand', 'orre_rules_online_team_rand'}, '''
        GSthreadSwitch __error __memcpy_chk _exit atoi bcmp colo_fatal colo_gen4_rules colo_log
        colo_netcoop_battle_begin colo_netcoop_guest colo_netcoop_rand colo_netcoop_title
        colo_replay_hooks colo_replay_line colo_time_ticks
        connect fflush getenv ioctl memcmp memcpy menuColosseumBattle menuTitleBattlePreReadCheck
        orre_rules_low_alloc orre_rules_online_create_save orre_rules_online_describe_code
        orre_rules_online_is_code recv send setsockopt snprintf socket sscanf strchr strcmp
        strncmp strstr strtol vsnprintf
    ''', {
        'savedataCreate': 'orre_rules_online_create_save',
        'colo_online_title': 'orre_rules_online_title',
        'colo_online_rand': 'orre_rules_online_rand',
        'colo_online_team_rand': 'orre_rules_online_team_rand',
        'colo_is_code': 'orre_rules_online_is_code',
        'colo_describe_code': 'orre_rules_online_describe_code',
    }),
    'netcoop.c': ({'colo_netcoop_guest', 'colo_netcoop_title', 'colo_netcoop_rand', 'colo_netcoop_battle_begin'}, '''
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
    'randomizer.c': ({'colo_randomizer_species', 'colo_randomizer_rules_changed'}, 'orre_rules_read32', {}),
    'shiny.c': ({'colo_shiny_rules_changed'}, '', {}),
    'replay.c': ({'colo_replay_hooks', 'colo_replay_line'}, '''
        GXPC_ExtOverlaySet _exit colo_log colo_time_ticks fflush snprintf sscanf strcmp strncmp
    ''', {}),
}

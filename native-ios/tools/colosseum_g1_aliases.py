"""Explicit calling conventions for block-scope declarations reached by GC6E01 G1."""
from collections import defaultdict
import hashlib
import re
import subprocess

from extra_data import replace_symbols, split_top
from function_providers import FUNCTION
from symbol_bindings import Scalar, Signature, parse_signature

# Each row fixes the caller unit, number of calls, and the two scalar ABIs.
# A dash in a scalar separates its extension attribute from its LLVM type.
ROWS = """
    floorRequestChange__c916 game_gs_title_80020F54 1 i32 i32 => void i32
    fn_8011B67C__c151 game_fight_out_pokemon_exact_802096E8 3 i32 ptr i32 => i32 ptr zeroext-i16
    fn_8011B67C__c629 game_fight_out_pokemon_exact_802096E8 1 i32 ptr i32 => i32 ptr zeroext-i16
    fn_8018F4C8__c1089 game_gs_title_80020F54 1 void ptr i32 ptr ptr => void ptr zeroext-i8 ptr ptr
    fn_801D0748__c591 game_gs_title_80020618 1 void i32 i32 i32 => i32 i32 i32 i32
    gamedataAttestCheckValid__c1792 game_pokemon_range_exact_801229F4 1 i32 i32 => i32 ptr
    gamedataAttestCheckValid__c1832 game_pokemon_range_exact_80123E70 1 i32 i32 => i32 ptr
    gamedatasaveGetStatus__c822 game_gs_title_80020F54 2 i32 i32 i32 => i32 ptr zeroext-i16
    heroBiosGetExtraItemPtr__c592 game_hero_bios_exact_8012A450 1 i32 ptr i32 => ptr ptr zeroext-i16
    heroBiosGetHizukiItemPtr__c195 game_hero_bios_exact_8012A450 1 i32 ptr i32 => ptr ptr zeroext-i16
    heroBiosGetHizukiNamePtr__c79 game_hero_bios_exact_8012A450 1 i32 ptr => ptr ptr
    heroBiosGetItemBallPtr__c527 game_hero_bios_exact_8012A450 1 i32 ptr i32 => ptr ptr zeroext-i16
    heroBiosGetItemKoronPtr__c291 game_hero_bios_exact_8012A450 1 i32 ptr i32 => ptr ptr zeroext-i16
    heroBiosGetItemNormalPtr__c658 game_hero_bios_exact_8012A450 1 i32 ptr i32 => ptr ptr zeroext-i16
    heroBiosGetItemSeedPtr__c380 game_hero_bios_exact_8012A450 1 i32 ptr i32 => ptr ptr zeroext-i16
    heroBiosGetItemSkillPtr__c456 game_hero_bios_exact_8012A450 1 i32 ptr i32 => ptr ptr zeroext-i16
    heroBiosGetPokemonPtr__c714 game_hero_bios_exact_8012A450 1 i32 ptr i32 => ptr ptr zeroext-i16
    joutaiDataBiosGetStatusKind__c27 game_fight_out_pokemon_exact_802096E8 3 zeroext-i16 i32 => zeroext-i16 zeroext-i16
    joutaiDataBiosGetStatusKind__c564 game_fight_out_pokemon_exact_802096E8 1 i32 i32 => zeroext-i16 zeroext-i16
    menuCloseCustom__c834 game_menuSub 1 void i32 i32 i32 => i32 i32 i32 zeroext-i8
    menuColosseumBattle__c769 game_gs_title_80020F54 2 i32 i32 => void i32
    menuModelInit__c957 game_gs_title_80020F54 1 void ptr signext-i16 signext-i16 => i32 ptr i32 i32
    menuNameEntryGetLastName__c1151 game_gs_title_80020F54 1 void ptr => i32 ptr
    menuOpenCustom__c607 game_menuSub 1 i32 i32 ptr ptr i32 i32 i32 => i32 i32 i32 ptr i32 zeroext-i8 i32
    menuPokemonModelRequestById__c1024 game_gs_title_80020F54 1 void ptr i32 => i32 ptr i32
    menuSubOpenYesNo__c713 game_gs_title_80020F54 2 signext-i8 i32 i32 i32 i32 => signext-i8 zeroext-i8 signext-i16 signext-i16 i32
    peopleInfoBiosGetPtr__c1057 game_gs_title_80020F54 1 ptr i32 => ptr ptr
    pokemonBiosGetPokemonWazaPtr__c474 game_pokemon_data 1 ptr ptr i32 i32 => ptr ptr zeroext-i16 zeroext-i8
    pokemonBiosGetPokemonWazaPtr__c544 game_pokemon_data 1 ptr ptr i32 i32 => ptr ptr zeroext-i16 zeroext-i8
    pokemonBiosGetPokemonWazaPtr__c609 game_pokemon_data 1 ptr ptr i32 i32 => ptr ptr zeroext-i16 zeroext-i8
    savedataCreate__c1177 game_gs_title_80020F54 1 void i32 ptr => i32 ptr ptr
    savedataGetStatus__c1126 game_menu_menu_middle_exact_8006A65C 1 ptr i32 i32 => i32 ptr zeroext-i16
    sndBSearch__c615 musyx_runtime_synthdata 1 ptr ptr ptr zeroext-i16 i32 ptr => ptr ptr ptr i32 i32 ptr
    std104_soundSetBackgroundMusic__c1207 game_gs_title_80020F54 1 void i32 i32 i32 => i32 i32 i32 i32
    wazaDataBiosGetTypeId__c405 game_waza 1 zeroext-i8 ptr i32 => zeroext-i8 ptr zeroext-i16
    wazaGetStatus__c1300 game_fight_out_pokemon 1 i32 ptr i32 i32 i32 => i32 ptr zeroext-i16 zeroext-i16 i32
    wazaGetStatus__c1345 game_fight_out_pokemon 1 i32 ptr i32 i32 i32 => i32 ptr zeroext-i16 zeroext-i16 i32
    windowCheckCursor__c726 game_menuSub 1 void i32 i32 => i32 i32 zeroext-i8
    windowGetActiveID__c542 game_menuSub 1 ptr => i32
"""
# Newly reachable calls whose ABI differences are scalar widths or discarded results.
ROWS = ROWS.rstrip() + """
    GSmsgGetText__c120 game_pcbox_r54_80134EF0_suffix 1 void ptr i32 i32 => ptr ptr i32 i32
    fn_80119E10__c1958 game_field_exact_8011B444 2 zeroext-i16 i32 => zeroext-i16 zeroext-i16
    fn_80119F90__c2025 game_field_exact_8011B444 1 void ptr i32 => void ptr zeroext-i16
    fn_80119F90__c2056 game_field_exact_8011B444 1 void ptr i32 => void ptr zeroext-i16
    fn_80119FB0__c2019 game_field_exact_8011B444 1 void ptr i32 => void ptr zeroext-i8
    fn_80119FB0__c2052 game_field_exact_8011B444 1 void ptr i32 => void ptr zeroext-i8
    fn_80119FB0__c970 game_field_candidate_8011B2C0 2 void ptr i32 => void ptr zeroext-i8
    fn_80119FC0__c2013 game_field_exact_8011B444 1 void ptr i32 => void ptr zeroext-i8
    fn_80119FC0__c2047 game_field_exact_8011B444 1 void ptr i32 => void ptr zeroext-i8
    fn_80119FD0__c1002 game_field_candidate_8011B2C0 2 void ptr signext-i8 => void ptr zeroext-i8
    fn_80119FD0__c2007 game_field_exact_8011B444 1 void ptr i32 => void ptr zeroext-i8
    fn_80119FD0__c2042 game_field_exact_8011B444 1 void ptr i32 => void ptr zeroext-i8
    fn_80119FE0__c2002 game_field_exact_8011B444 1 void ptr i32 => void ptr zeroext-i16
    fn_80119FE0__c2036 game_field_exact_8011B444 1 void ptr i32 => void ptr zeroext-i16
    fn_80119FF0__c1997 game_field_exact_8011B444 1 void ptr i32 => void ptr zeroext-i16
    fn_80119FF0__c2031 game_field_exact_8011B444 1 void ptr i32 => void ptr zeroext-i16
    fn_8011A030__c1036 game_field_candidate_8011B2C0 1 i32 ptr => zeroext-i8 ptr
    fn_8011A090__c1952 game_field_exact_8011B444 4 i32 ptr => zeroext-i16 ptr
    fn_80142A88__c313 game_pcbox_r54_80134EF0_suffix 1 void ptr i32 => void ptr zeroext-i16
    joutaiDataBiosGetMaxStack__c839 game_field_candidate_8011B2C0 1 i32 zeroext-i16 => zeroext-i8 zeroext-i16
    joutaiDataBiosGetStatusKind__c1073 game_fight_out_pokemon_exact_802096E8 1 zeroext-i16 i32 => zeroext-i16 zeroext-i16
    joutaiDataBiosGetStatusKind__c1940 game_field_exact_8011B444 1 i32 zeroext-i16 => zeroext-i16 zeroext-i16
    joutaiDataBiosGetStatusKind__c1970 game_field_exact_8011B444 1 i32 zeroext-i16 => zeroext-i16 zeroext-i16
    joutaiDataBiosGetStatusKind__c1985 game_field_exact_8011B444 2 i32 zeroext-i16 => zeroext-i16 zeroext-i16
    joutaiDataBiosGetStatusKind__c252 game_fight_out_pokemon_exact_802096E8 1 i32 i32 => zeroext-i16 zeroext-i16
    joutaiDataBiosGetStatusKind__c340 game_fight_out_pokemon_exact_802096E8 1 zeroext-i16 i32 => zeroext-i16 zeroext-i16
    joutaiDataBiosGetStatusKind__c681 game_field_candidate_8011B2C0 1 i32 zeroext-i16 => zeroext-i16 zeroext-i16
    joutaiDataBiosGetStatusKind__c689 game_fight_out_pokemon_exact_802096E8 1 i32 i32 => zeroext-i16 zeroext-i16
    pokemonBiosGetPokemonWazaPtr__c400 game_pokemon_data 1 ptr ptr i32 i32 => ptr ptr zeroext-i16 zeroext-i8
    pokemonBiosGetPokemonWazaPtr__c673 game_pokemon_data 2 ptr ptr i32 i32 => ptr ptr zeroext-i16 zeroext-i8
    pokemonCreateRndFit__c1597 game_hero_pokemon 1 i32 ptr i32 i32 i32 i32 => i32 ptr signext-i8 signext-i8 signext-i8 i32
    pokemonCreateRndFit__c1684 game_hero_pokemon 1 i32 ptr i32 i32 i32 i32 => i32 ptr signext-i8 signext-i8 signext-i8 i32
    pokemonInitAry__c224 game_pcbox_r54_80134EF0_suffix 1 void ptr i32 => void ptr zeroext-i16
    pokemonWazaGetMaxPP__c314 game_pokemon_data 1 i32 ptr i32 => i32 ptr zeroext-i16
    wazaDataBiosGetPtr__c121 game_pokemon_data 1 ptr i32 => ptr zeroext-i16
    wazaDataBiosSetTypeId__c319 game_waza 1 void ptr i32 zeroext-i8 => void ptr zeroext-i16 zeroext-i8
    wazaGetStatus__c1136 game_fight_out_pokemon_exact_802096E8 1 i32 ptr i32 i32 i32 => i32 ptr zeroext-i16 zeroext-i16 i32
"""
ROWS = ROWS.rstrip() + """
    fightTrainerGetStatus__c1203 game_fight_trainer_exact_801F9790 1 ptr ptr i32 i32 i32 => ptr ptr zeroext-i16 i32 i32
    fightTrainerGetStatus__c1372 game_fight_trainer_exact_801FA634 2 ptr ptr i32 i32 i32 => ptr ptr zeroext-i16 i32 i32
    pokemonBiosGetPokemonWazaPtr__c674 game_pokemon_range_801237B8 2 ptr ptr i32 i32 => ptr ptr zeroext-i16 zeroext-i8
    pokemonGetStatus__c401 game_pokemon_range_801237B8 2 i32 ptr i32 i32 zeroext-i16 => i32 ptr i32 i32 i32
    pokemonSetStatus__c545 game_pokemon_range_801237B8 3 void ptr i32 zeroext-i16 i32 i32 => void ptr i32 i32 i32 i32
    pokemonSetStatus__c610 game_pokemon_range_801237B8 2 void ptr i32 zeroext-i16 i32 zeroext-i16 => void ptr i32 i32 i32 i32
    pokemonSetStatus__c729 game_pokemon_range_801237B8 2 void ptr i32 zeroext-i16 i32 zeroext-i16 => void ptr i32 i32 i32 i32
    wazaGetMaxPP__c475 game_pokemon_range_801237B8 1 zeroext-i8 zeroext-i16 zeroext-i8 => zeroext-i8 i32 zeroext-i8
"""
POINTER_ROWS = """
    gfxLoadTexture__c677 game_GSmsg_800F9D04 1 void i32 i32 => void i32 ptr
    GScharCmp__c874 game_hero_savedata_exact_80129280 1 i32 i32 ptr => i32 ptr ptr
    fn_8011B950__c1105 game_fight_out_pokemon_exact_802096E8 1 i32 i32 i32 => void ptr zeroext-i16
    gamedataGetStatus__c1563 game_hero_pokemon 1 i32 i32 i32 => i32 ptr i32
    gamedataGetStatus__c1661 game_hero_pokemon 1 i32 i32 i32 => i32 ptr i32
    heroCatchPokemon__c1631 game_hero_pokemon 1 i32 i32 ptr i32 i32 i32 => i32 ptr ptr i32 i32 zeroext-i8
    heroCatchPokemon__c1705 game_hero_pokemon 1 i32 i32 ptr i32 i32 i32 => i32 ptr ptr i32 i32 zeroext-i8
    heroGetStatus__c595 game_hero_savedata_exact_80129280 6 ptr ptr i32 i32 => i32 ptr i32 i32
    heroGetStatus__c919 game_hero_savedata_exact_80129280 8 ptr ptr i32 i32 => i32 ptr i32 i32
    joutaiDataBiosGetObjectKind__c1934 game_field_exact_8011B444 1 ptr zeroext-i16 => zeroext-i8 zeroext-i16
    joutaiDataBiosGetObjectKind__c1964 game_field_exact_8011B444 1 ptr zeroext-i16 => zeroext-i8 zeroext-i16
    joutaiDataBiosGetObjectKind__c1980 game_field_exact_8011B444 2 ptr zeroext-i16 => zeroext-i8 zeroext-i16
    joutaiDataBiosGetObjectKind__c735 game_field_candidate_8011B2C0 1 ptr zeroext-i16 => zeroext-i8 zeroext-i16
    pokemonBiosGetPokemonDataId__c85 game_memo_candidate_8025FF18 1 i32 i32 => zeroext-i16 ptr
    pokemonBiosGetPokemonWazaPtr__c225 game_pokemon_data 1 ptr i32 i32 i32 => ptr ptr zeroext-i16 zeroext-i8
    pokemonCreate__c1580 game_hero_pokemon 1 void ptr i32 i32 i32 => void ptr i32 i32 ptr
    pokemonCreate__c1673 game_hero_pokemon 1 void ptr i32 i32 i32 => void ptr i32 i32 ptr
    pokemonGetStatus__c1824 game_pokemon_range_exact_80123E70 2 i32 ptr i32 i32 zeroext-i16 => i32 ptr i32 i32 i32
    statusGetStatus__c1946 game_field_exact_8011B444 1 ptr ptr ptr i32 i32 i32 => i32 i32 i32 i32 i32 i32
    statusGetStatus__c1975 game_field_exact_8011B444 1 ptr ptr ptr i32 i32 i32 => i32 i32 i32 i32 i32 i32
    statusGetStatus__c1991 game_field_exact_8011B444 2 ptr ptr ptr i32 i32 i32 => i32 i32 i32 i32 i32 i32
    statusGetStatus__c789 game_field_candidate_8011B2C0 1 ptr ptr ptr i32 i32 i32 => i32 i32 i32 i32 i32 i32
    wazaGetMaxPP__c1816 game_pokemon_range_exact_80123E70 1 zeroext-i8 zeroext-i16 zeroext-i8 => zeroext-i8 i32 zeroext-i8
    wazaGetStatus__c230 game_waza 1 i32 i32 i32 i32 i32 => i32 ptr zeroext-i16 zeroext-i16 i32
"""
# The battle-floor dependencies reached by the title's battle menu.
FLOOR_ROWS = """
    fightEncountDataBiosGetFightFloorDataId__c2112 game_fight_floor_exact_801F4460 1 i32 i32 => i32 ptr
    fightEncountDataBiosGetFightKind__c2119 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightEncountDataBiosGetPtr__c2108 game_fight_floor_exact_801F4460 3 i32 i32 => ptr zeroext-i16
    fightEncountDataBiosGetTrainer__c2116 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightFloorBiosGetFightSidePtr__c2199 game_fight_floor_exact_801F4460 1 ptr ptr i32 => ptr ptr zeroext-i16
    fightFloorBiosGetJoutaiPtr__c2197 game_fight_floor_exact_801F4460 1 ptr ptr i32 => ptr ptr zeroext-i16
    fightFloorDataBiosGetPtr__c2060 game_fight_floor_exact_801F4460 1 ptr i32 => ptr zeroext-i16
    fightFloorGetStatus__c2053 game_fight_floor_candidate_801F1B14 1 i32 ptr i32 i32 zeroext-i16 => i32 ptr i32 i32 i32
    fightFloorGetStatus__c2053 game_fight_floor_candidate_801F2B5C 1 i32 ptr i32 i32 zeroext-i16 => i32 ptr i32 i32 i32
    fightFloorGetStatus__c2053 game_fight_floor_candidate_801F37B0 1 i32 ptr i32 i32 zeroext-i16 => i32 ptr i32 i32 i32
    fightFloorGetStatus__c2053 game_fight_floor_candidate_801F61EC 1 i32 ptr i32 i32 zeroext-i16 => i32 ptr i32 i32 i32
    fightFloorGetStatus__c2053 game_fight_floor_exact_801F4460 1 i32 ptr i32 i32 zeroext-i16 => i32 ptr i32 i32 i32
    fightFloorLoopValidFightOutPokemon__c2080 game_fight_floor_exact_801F4460 2 void ptr ptr ptr i32 => zeroext-i8 ptr ptr ptr zeroext-i8
    fightKindDataBiosGetBackSaveDataFlag__c2141 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightKindDataBiosGetBossFlag__c2185 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightKindDataBiosGetCallFlag__c2153 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightKindDataBiosGetDarkpokemonHypermodeFlag__c2191 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightKindDataBiosGetDoBadgeCheckFlag__c2144 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightKindDataBiosGetDoCriticalAttackFlag__c2175 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightKindDataBiosGetDoHizukiAiFlag__c2177 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightKindDataBiosGetDoHizukiMiyaburiFlag__c2179 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightKindDataBiosGetDoItemSoubiTokukoutokubouupFlag__c2181 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightKindDataBiosGetDoZukanMitaFlag__c2146 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightKindDataBiosGetDoZukanTukamaetaFlag__c2148 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightKindDataBiosGetDorobouFlag__c2187 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightKindDataBiosGetDrawFlag__c2159 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightKindDataBiosGetGetExpFlag__c2162 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightKindDataBiosGetGetFriendFlag__c2171 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightKindDataBiosGetGetInfectPokerusFlag__c2173 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightKindDataBiosGetGetNekoniKobanFlag__c2169 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightKindDataBiosGetGetOkaneFlag__c2167 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightKindDataBiosGetHostEnemyMsgFlag__c2195 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightKindDataBiosGetKeikentihueruFlag__c2183 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightKindDataBiosGetMonohiroiFlag__c2189 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightKindDataBiosGetName__c2139 game_fight_floor_exact_801F4460 1 i32 i32 => i32 ptr
    fightKindDataBiosGetNigeruFlag__c2156 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightKindDataBiosGetOkanePoolFlag__c2165 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightKindDataBiosGetPokemonStatusMenuSubbarFlag__c2193 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightKindDataBiosGetPtr__c2137 game_fight_floor_exact_801F4460 26 i32 i32 => ptr zeroext-i16
    fightKindDataBiosGetUseItemFlag__c2150 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightSideCheckValid__c18 game_fight_floor_candidate_801F1B14 1 i32 ptr => i32 i32
    fightSideCheckValid__c18 game_fight_floor_candidate_801F2B5C 1 i32 ptr => i32 i32
    fightSideCheckValid__c18 game_fight_floor_candidate_801F37B0 1 i32 ptr => i32 i32
    fightSideCheckValid__c18 game_fight_floor_candidate_801F61EC 1 i32 ptr => i32 i32
    fightSideCheckValid__c18 game_fight_floor_exact_801F4460 1 i32 ptr => i32 i32
    fightSideGetValidFightTrainerPtr__c1385 game_fight_floor_candidate_801F37B0 1 ptr ptr zeroext-i16 => i32 i32 zeroext-i16
    fightSideGetValidFightTrainerPtr__c1385 game_fight_floor_exact_801F4460 1 ptr ptr zeroext-i16 => i32 i32 zeroext-i16
    fightTrainerGetValidFightOutPokemonPtr__c1406 game_fight_floor_candidate_801F37B0 1 ptr ptr zeroext-i16 => ptr ptr i32
    fightTrainerGetValidFightOutPokemonPtr__c1406 game_fight_floor_exact_801F4460 1 ptr ptr zeroext-i16 => ptr ptr i32
    fightTypeDataBiosGetEntryPokemonNum__c2130 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightTypeDataBiosGetFightoutPokemonNum__c2132 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightTypeDataBiosGetName__c2125 game_fight_floor_exact_801F4460 1 i32 i32 => i32 ptr
    fightTypeDataBiosGetPtr__c2122 game_fight_floor_exact_801F4460 4 i32 i32 => ptr zeroext-i16
    fightTypeDataBiosGetTrainerNum__c2128 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i8 ptr
    fightTypeGetFightSideFightOutPokemonMax__c2135 game_fight_floor_exact_801F4460 1 i32 i32 => zeroext-i16 zeroext-i16
    fn_8011B67C__c2072 game_fight_floor_exact_801F4460 1 i32 ptr i32 => i32 ptr zeroext-i16
    heroGetStatus__c661 game_hero_savedata_exact_80129280 1 ptr ptr i32 i32 => i32 ptr i32 i32
    joutaiDataBiosGetStatusKind__c2068 game_fight_floor_exact_801F4460 2 i32 i32 => zeroext-i16 zeroext-i16
    pokemonCheckValid__c717 game_hero_savedata_exact_80129280 1 i32 ptr => zeroext-i8 ptr
    pokemonGetStatus__c2088 game_fight_floor_exact_801F4460 11 i32 i32 i32 i32 i32 => i32 ptr i32 i32 i32
    pokemonSetWazaStatus__c1800 game_pokemon_range_exact_801229F4 1 signext-i8 ptr zeroext-i16 ptr => signext-i8 ptr i32 zeroext-i8
    statusCheckWriteJoutaiDataId__c2076 game_fight_floor_exact_801F4460 1 i32 ptr i32 => i32 ptr zeroext-i16
    std103_battleGetResult__c2092 game_fight_floor_exact_801F4460 1 i32 => zeroext-i16
"""
# The additional image reaches the battle setup and move-result handlers.
FLOOR_ROWS = FLOOR_ROWS.rstrip() + """
    GSmodelGetPart__c13 game_field_candidate_801183EC 1 ptr i32 i32 => ptr ptr i32
    fightFloorBiosGetFightFloorPtr__c2008 game_fight_floor_exact_801F4460 1 i32 => ptr
    fightFloorDataBiosGetPtr__c2003 game_fight_floor_exact_801F4460 1 i32 zeroext-i16 => ptr zeroext-i16
    fightFloorDataBiosSetFloorDataId__c2020 game_fight_floor_exact_801F4460 1 void i32 zeroext-i16 => void ptr zeroext-i16
    fightFloorDataBiosSetName__c2014 game_fight_floor_exact_801F4460 1 void i32 i32 => void ptr i32
    fightFloorGetStatus__c1998 game_fight_floor_exact_801F4460 1 i32 i32 i32 i32 i32 => i32 ptr i32 i32 i32
    fightTargetGetPtr__c47 game_fight_target_exact_801F0204 1 ptr i32 i32 i32 => i32 i32 i32 i32
    floorOpenModel__c1247 game_field_exact_80117E58 1 ptr i32 i32 => i32 i32 i32
    joutaiDataBiosGetObjectKind__c1619 game_field_exact_8011A280 2 ptr zeroext-i16 => zeroext-i8 zeroext-i16
    statusCheckWriteJoutaiDataId__c2032 game_fight_floor_exact_801F4460 1 i32 i32 zeroext-i16 => i32 ptr zeroext-i16
    statusGetStatus__c1652 game_field_exact_8011A280 2 ptr ptr ptr i32 i32 i32 => i32 i32 i32 i32 i32 i32
    fightActionBiosSetActorFightTargetPtr__c791 game_fight_action_range_candidate_801F1170 1 void ptr i32 => void ptr ptr
    fightActionBiosSetBuffDataPtr__c683 game_fight_action_range_candidate_801F1170 1 void ptr i32 => void ptr ptr
    fightActionBiosSetFightActionDataPtr__c558 game_fight_action_range_candidate_801F1170 1 void ptr i32 => void ptr ptr
    fightActionBiosSetMotoFightActionDataPtr__c841 game_fight_action_range_candidate_801F1170 1 void ptr i32 => void ptr ptr
    itemGetStatus__c1758 game_pokemon_range_exact_801229F4 2 i32 i32 i32 i32 i32 => i32 ptr zeroext-i16 zeroext-i16 zeroext-i16
    itemGetStatus__c1765 game_pokemon_range_exact_801229F4 1 i32 i32 zeroext-i16 i32 i32 => i32 ptr zeroext-i16 zeroext-i16 zeroext-i16
    wazaGetStatus__c975 game_fight_out_pokemon_exact_802096E8 1 ptr ptr i32 i32 i32 => i32 ptr zeroext-i16 zeroext-i16 i32
    windowGetActiveID__c882 game_menuSub 1 ptr => i32
    wsRunScript__c947 game_fight_range_exact_8022DCB8 1 void ptr i32 i32 => void ptr ptr zeroext-i8
"""
# Pointers and scalar widths used by the additional image's retained callbacks.
FLOOR_ROWS = FLOOR_ROWS.rstrip() + """
    _fightFloorCreateFightOutPokemonPtrAry__FP11FIGHT_FLOORPP15FightOutPokemonbUcP15FightOutPokemon__c738 game_fight_floor_candidate_801F2350 1 i32 i32 ptr i32 i32 i32 => i32 ptr ptr zeroext-i8 zeroext-i8 ptr
    fightOutPokemonGetTokuseiDataId__c903 game_fight_range_exact_8021C0F4 1 i32 i32 => zeroext-i16 ptr
    fightTargetGetPtrAsNowFightType__c1876 game_fight_floor_exact_801F33E8 3 ptr i32 ptr => ptr i32 i32
    fightTargetGetPtrAsNowFightType__c1897 game_fight_floor_exact_801F33E8 3 ptr i32 ptr => ptr i32 i32
    fightTargetGetPtr__c793 game_fight_menu 1 i32 i32 ptr i32 => i32 i32 i32 i32
    fightTargetGetTragetPtrToRelativeHostSideFightTargetId__c843 game_fight_menu 1 i32 ptr i32 => i32 i32 i32
    fightTypeDataBiosGetEntryPokemonNum__c509 game_fight_target_exact_801F0204 1 i32 i32 => zeroext-i8 ptr
    fightTypeDataBiosGetFightoutPokemonNum__c167 game_fight_target_exact_801F0204 1 i32 i32 => zeroext-i8 ptr
    fightTypeDataBiosGetFightoutPokemonNum__c436 game_fight_target_exact_801F0204 1 i32 i32 => zeroext-i8 ptr
    fightTypeDataBiosGetPtr__c356 game_fight_target_exact_801F0204 1 i32 i32 => ptr zeroext-i16
    fightTypeDataBiosGetPtr__c642 game_fight_target_exact_801F0204 1 i32 i32 => ptr zeroext-i16
    fightTypeDataBiosGetTrainerNum__c267 game_fight_target_exact_801F0204 1 i32 i32 => zeroext-i8 ptr
    menuOpenCustom__c927 game_menuSub 1 void i32 ptr ptr i32 i32 i32 => i32 i32 i32 ptr i32 zeroext-i8 i32
    peopleIsInGroup__c520 game_floor 1 i32 i32 i32 => ptr i32 i32
    peopleOpen__c448 game_floor 1 i32 i32 i32 i32 => ptr i32 i32 i32
    pokemonGetSoubiItemDataId__c892 game_fight_out_pokemon 1 i32 ptr => zeroext-i16 i32
    pokemonGetStatus__c155 game_fight_range_8022BE2C 1 i32 i32 i32 i32 i32 => i32 ptr i32 i32 i32
    pokemonGetStatus__c255 game_fight_range_8022BE2C 1 i32 i32 i32 i32 i32 => i32 ptr i32 i32 i32
    pokemonGetStatus__c269 game_fight_trainer_ai_waza_damage 1 i32 i32 i32 i32 i32 => i32 ptr i32 i32 i32
    pokemonGetStatus__c343 game_fight_range_8022BE2C 1 i32 i32 i32 i32 i32 => i32 ptr i32 i32 i32
    pokemonGetStatus__c426 game_fight_range_8022BE2C 1 i32 i32 i32 i32 i32 => i32 ptr i32 i32 i32
    pokemonGetStatus__c497 game_fight_range_8022BE2C 1 i32 i32 i32 i32 i32 => i32 ptr i32 i32 i32
    pokemonGetStatus__c565 game_fight_range_8022BE2C 1 i32 i32 i32 i32 i32 => i32 ptr i32 i32 i32
    pokemonGetStatus__c70 game_gbaCommunication_exact_800973EC 1 i32 i32 i32 i32 i32 => i32 ptr i32 i32 i32
    wsRunScript__c431 game_fight_range_exact_80222C44 1 void ptr i32 i32 => void ptr ptr zeroext-i8
    wsRunScript__c807 game_fight_range_exact_8022DCB8 1 void ptr i32 i32 => void ptr ptr zeroext-i8
"""
FLOOR_ROWS = FLOOR_ROWS.rstrip() + """
    fightSideGetValidFightTrainerPtr__c1586 game_fight_floor_candidate_801F61EC 1 ptr ptr zeroext-i16 => i32 i32 zeroext-i16
    fightTargetGetPtr__c1569 game_fight_floor_candidate_801F61EC 1 ptr i32 ptr zeroext-i16 => i32 i32 i32 i32
    fightFloorLoopValidFightOutPokemon__c29_empty game_fight_range_80211A00 4 void i32 ptr i32 i32 => zeroext-i8 ptr ptr ptr zeroext-i8
    fightFloorLoopValidFightOutPokemon__c29_buffer game_fight_range_80211A00 2 void i32 ptr ptr i32 => zeroext-i8 ptr ptr ptr zeroext-i8
    fightOutPokemonIsPokemonJoutaiDataId__c639 game_fight_range_exact_8022DCB8 1 signext-i8 i32 i32 => signext-i16 ptr ptr
    fightOutPokemonIsPokemonJoutaiDataId__c856 game_fight_range_exact_8021C0F4 1 zeroext-i8 i32 i32 => signext-i16 ptr ptr
    fightOutPokemonIsPokemonJoutaiDataId__c858 game_fight_range_exact_8022DCB8 1 zeroext-i8 ptr i32 => signext-i16 ptr ptr
    joutaiDataBiosGetStatusKind__c22 game_fight_out_pokemon_candidate_80202810 7 zeroext-i16 ptr => zeroext-i16 zeroext-i16
    peopleInfoBiosGetPtr__c1739 game_hero_move 1 ptr i32 => ptr ptr
    peopleSearchID__c80 game_hero_move 1 ptr i32 => ptr ptr
    pokemonGetStatus__c351_word game_fight_range_exact_80222C44 3 i32 i32 i32 i32 i32 => i32 ptr i32 i32 i32
    pokemonGetStatus__c351_pointer game_fight_range_exact_80222C44 4 i32 ptr i32 i32 i32 => i32 ptr i32 i32 i32
"""
STATUS_IDS = {'fightOutPokemonIsPokemonJoutaiDataId__c639': '60',
              'fightOutPokemonIsPokemonJoutaiDataId__c856': '11',
              'fightOutPokemonIsPokemonJoutaiDataId__c858': '59'}
MIXED_ALIASES = {
    'game_fight_range_80211A00': 'fightFloorLoopValidFightOutPokemon__c29',
    'game_fight_range_exact_80222C44': 'pokemonGetStatus__c351',
}
POINTER_WORD_PROVIDERS = {'peopleInfoBiosGetPtr__c1739': 'getObjID', 'peopleSearchID__c80': 'peopleIsInGroup'}
POINTER_ALIASES = frozenset(line.split()[0] for line in (POINTER_ROWS.rstrip() + FLOOR_ROWS).strip().splitlines())
TABLE_GETTERS = {
    'fightEncountDataBiosGet': 'fightEncountDataBiosGetPtr__c2108',
    'fightKindDataBiosGet': 'fightKindDataBiosGetPtr__c2137',
    'fightTypeDataBiosGet': 'fightTypeDataBiosGetPtr__c2122',
}
VARIADIC = 'menuOpenCustom'
FIXED_SCRIPT_WORDS = {'wsRunScript__c431': 2151122846, 'wsRunScript__c807': 2151126631}
PLAYTIME = 'fn_80005748'
UNSIGNED_CONVERSION = '__cvt_fp2unsigned'



def abi(words):
    def scalar(word):
        extension, _, kind = word.rpartition('-')
        return Scalar(kind, extension)
    result, *arguments = map(scalar, words.split())
    return Signature(result, tuple(arguments))


def specs():
    for row in (ROWS.rstrip() + POINTER_ROWS.rstrip() + FLOOR_ROWS).strip().splitlines():
        alias, unit, count, signature = row.split(maxsplit=3)
        source, destination = signature.split(' => ')
        yield alias, unit, int(count), abi(source), abi(destination)


def wrapper(alias, source, destination):
    target = alias.rsplit('__c', 1)[0]
    parameters = ', '.join(f'{arg.argument()} %a{i}' for i, arg in enumerate(source.arguments))
    lines = [f'define {source.result.llvm()} @{alias}({parameters}) {{', 'entry:']

    def convert(value, before, after, name):
        if before.kind == after.kind:
            return value
        if name == 'returned' and after.kind == 'ptr' and alias in POINTER_ALIASES:
            # The fixed caller immediately recovers the logical word with ptrtoint.
            lines.append(f'  %returned.word = zext {before.kind} {value} to i64')
            operation = 'inttoptr i64 %returned.word to ptr'
        elif before.kind == 'i32' and after.kind == 'ptr':
            lines.extend([
                f'  %{name}.base = load i64, ptr @orre_guest_base, align 8',
                f'  %{name}.offset = zext i32 {value} to i64',
                f'  %{name}.absolute = add i64 %{name}.base, %{name}.offset',
                f'  %{name}.null = icmp eq i32 {value}, 0',
                f'  %{name}.address = select i1 %{name}.null, i64 0, i64 %{name}.absolute',
            ])
            operation = f'inttoptr i64 %{name}.address to ptr'
        elif before.kind == 'ptr' and after.kind == 'i32':
            operation = f'ptrtoint ptr {value} to i32'
        elif alias == 'pokemonSetWazaStatus__c1800' and name == 'arg2' and before.kind == 'ptr' and after.kind == 'i8':
            # The caller forwards the replacement flag (0 or 1) through a pointer declaration.
            operation = f'ptrtoint ptr {value} to i8'
        elif alias == 'joutaiDataBiosGetStatusKind__c22' and name == 'arg0' and (before.kind, after.kind) == ('ptr', 'i16'):
            operation = f'ptrtoint ptr {value} to i16'
        elif alias in STATUS_IDS and name == 'returned' and (before.kind, after.kind) == ('i16', 'i8'):
            operation = f'trunc i16 {value} to i8'
        elif before.kind == 'i32' and after.kind in ('i8', 'i16'):
            operation = f'trunc i32 {value} to {after.kind}'
        elif before.kind in ('i8', 'i16') and after.kind == 'i32' and before.extension:
            extension = 'sext' if before.extension == 'signext' else 'zext'
            operation = f'{extension} {before.kind} {value} to i32'
        else:
            raise ValueError('GC6E01の別名に未確認の型変換があります: ' + alias)
        lines.append(f'  %{name} = {operation}')
        return f'%{name}'

    arguments = [arg.argument() + ' ' + convert(f'%a{i}', old, arg, f'arg{i}')
                 for i, (old, arg) in enumerate(zip(source.arguments, destination.arguments, strict=True))]
    declaration = destination.declaration(target)
    call_type = destination.result.llvm()
    if target == VARIADIC:
        declaration = declaration[:-1] + ', ...)'
        call_type += ' (' + ', '.join(arg.kind for arg in destination.arguments) + ', ...)'
    capture = source.result.kind != 'void' and destination.result.kind != 'void'
    lines.append('  ' + ('%result = ' if capture else '') + f'call {call_type} @{target}(' + ', '.join(arguments) + ')')
    if source.result.kind == 'void':
        lines.append('  ret void')
    elif not capture:
        # Call sites have been checked to discard this decompiler-inferred result.
        lines.append(f'  ret {source.result.kind} 0')
    else:
        value = convert('%result', destination.result, source.result, 'returned')
        lines.append(f'  ret {source.result.kind} {value}')
    return declaration, '\n'.join(lines + ['}'])


def normalize_playtime(text):
    """The EABI conversion and the retail title both use the integer return register."""
    header = rf'^(define .*?)float @{PLAYTIME}\(\)'
    statement = rf'^( +%[-.\w]+ = call )float (@{UNSIGNED_CONVERSION}\(float [^\n]+)$'
    result = r'^( +ret )float (%[-.\w]+)$'
    declare = rf'^(declare .*?)float (@{UNSIGNED_CONVERSION}\(float[^\n]+)$'
    sites = [fn for fn in FUNCTION.finditer(text) if re.match(header, fn[0])]
    if len(sites) != 1:
        raise ValueError('GC6E01のプレイ時間の提供元が一致しません')
    fn, = sites
    body, calls = re.subn(statement, r'\g<1>i32 \2', fn[0], flags=re.M)
    body, returns = re.subn(result, r'\g<1>i32 \2', body, flags=re.M)
    body = re.sub(header, rf'\g<1>i32 @{PLAYTIME}()', body, count=1)
    text = text[:fn.start()] + body + text[fn.end():]
    text, declarations = re.subn(declare, r'\g<1>i32 \2', text, flags=re.M)
    if (calls, returns, declarations) != (1, 1, 1):
        raise ValueError('GC6E01の符号なし整数への変換と戻り値が一致しません')
    return text


def fixed_script_word(body, definition, expected_address):
    word = re.fullmatch(r'ptrtoint ptr (%[-.\w]+) to i32', definition)
    if not word:
        return False
    absolute = re.search(r'^ +' + re.escape(word[1]) + r' = inttoptr i64 (%[-.\w]+) to ptr$', body, re.M)
    if not absolute:
        return False
    offset = re.search(r'^ +' + re.escape(absolute[1]) + r' = add i64 (%[-.\w]+), ' +
                       str(expected_address) + r'$', body, re.M)
    return bool(offset and re.search(r'^ +' + re.escape(offset[1]) +
                                     r' = load i64, ptr @orre_guest_base, align 8$', body, re.M))


def verify_pointer_uses(alias, body, call, source, destination):
    table = next((prefix for prefix in TABLE_GETTERS if alias.startswith(prefix)), None)
    integer_result = source.result.kind == 'ptr' and destination.result.kind != 'ptr'
    if integer_result or (table and alias == TABLE_GETTERS[table]):
        result = re.match(r'\s*(%[-.\w]+) = call ', call)
        if not result:
            raise ValueError('GC6E01の戻り値の使用先を確認できません: ' + alias)
        reference = re.compile(re.escape(result[1]) + r'(?![-.\w])')
        assignment = re.compile(r'^\s*' + re.escape(result[1]) + r' = ')
        uses = [line for line in body.splitlines() if reference.search(line) and not assignment.match(line)]
        if table:
            # An address from the typed getter remains a logical word until the matching table reader.
            expected = (r' +%[-.\w]+ = call i32 (?:\(i32\) )?@' + table + r'(?!Ptr__c)\w+__c\d+'
                        r'\(i32 (?:noundef )?' + re.escape(result[1]) + r'\)(?: #\d+)?')
        else:
            expected = r' +%[-.\w]+ = ptrtoint ptr ' + re.escape(result[1]) + r' to i32'
        if not uses or any(not re.fullmatch(expected, line) for line in uses):
            raise ValueError('GC6E01の戻り値に未確認の使い方があります: ' + alias)

    if not source.arguments:
        return
    parameters = re.search('@' + alias + r'\((.*)\)(?: #\d+)?$', call)
    arguments = split_top(parameters[1])
    for index, (original, expected, param) in enumerate(zip(source.arguments, destination.arguments, arguments, strict=True)):
        if (original.kind == 'ptr') == (expected.kind == 'ptr'):
            continue
        value = param.split()[-1]
        if original.kind == 'i32' and value == '0':
            continue
        if index == 1 and original.kind == 'i32' and value == STATUS_IDS.get(alias):
            continue
        definition = re.search(r'^ +' + re.escape(value) + r' = (.*)$', body, re.M)
        if definition and original.kind == 'i32':
            provider = POINTER_WORD_PROVIDERS.get(alias)
            if provider and re.fullmatch(r'call i32 @' + provider + r'\(i32 [^(),]+' +
                                         (r', i32 [^(),]+' if provider == 'peopleIsInGroup' else '') +
                                         r'\)(?: #\d+)?', definition[1]):
                continue
            # Null, a big-endian guest word read from memory, or the attestation
            # address returned by gamedataGetStatus with selector 1.
            logical = re.fullmatch(r'or i32 (%[-.\w]+), 0', definition[1])
            if logical and re.search(r'^ +' + re.escape(logical[1]) + r' = call i32 @llvm\.bswap\.i32\(i32 ', body, re.M):
                continue
            if alias == 'gfxLoadTexture__c677':
                pointer = re.fullmatch(r'ptrtoint ptr (%[-.\w]+) to i32', definition[1])
                cast = re.search(r'^ +' + re.escape(pointer[1]) + r' = inttoptr i64 (%[-.\w]+) to ptr$',
                                 body, re.M) if pointer else None
                tagged = re.search(r'^ +' + re.escape(cast[1]) +
                                   r' = select i1 (%[-.\w]+), i64 0, i64 (%[-.\w]+)$',
                                   body, re.M) if cast else None
                address = re.search(r'^ +' + re.escape(tagged[2]) +
                                    r' = add i64 (%[-.\w]+), (%[-.\w]+)$', body, re.M) if tagged else None
                if address and re.search(r'^ +' + re.escape(address[2]) +
                                         r' = load i64, ptr @orre_guest_base, align 8$', body, re.M):
                    continue
            if alias in FIXED_SCRIPT_WORDS and fixed_script_word(body, definition[1], FIXED_SCRIPT_WORDS[alias]):
                continue
            if alias.startswith('pokemonCreate__c') and re.fullmatch(
                    r'call i32 @gamedataGetStatus__c(?:1563|1661)\(i32 noundef 0, i32 noundef 1\) #\d+', definition[1]):
                continue
            # Selector 1 returns the logical address of the hero name.
            if alias == 'GScharCmp__c874' and re.fullmatch(
                    r'call i32 @heroGetStatus\(ptr noundef %[-.\w]+, i32 noundef 1, i32 noundef 0\) #\d+', definition[1]):
                continue
            if table and re.fullmatch(r'call i32 (?:\(i32\) )?@' + TABLE_GETTERS[table] +
                                      r'\(i32 [^()]+\)(?: #\d+)?', definition[1]):
                continue
            # The attack-Pokémon accessor returns a logical address loaded in guest byte order.
            if alias == 'pokemonGetStatus__c2088' and re.fullmatch(
                    r'call i32 @fightFloorBiosGetAttackPokemonPtr__c2096\(ptr [^()]+\)(?: #\d+)?', definition[1]):
                continue
        if definition and original.kind == 'ptr':
            if expected.kind == 'i8' and not (alias == 'pokemonSetWazaStatus__c1800' and
                                                '@pokemonOboeWaza(' in body.splitlines()[0]):
                raise ValueError('GC6E01の技の置換フラグの呼出元が一致しません: ' + alias)
            pointer = re.fullmatch(r'inttoptr i64 (%[-.\w]+) to ptr', definition[1])
            if pointer and re.search(r'^ +' + re.escape(pointer[1]) +
                                     r' = select i1 %[-.\w]+, i64 0, i64 %[-.\w]+$', body, re.M):
                continue
        raise ValueError('GC6E01の別名のゲストポインター引数を確認できません: ' + alias)


TITLE_MENU_UNIT = 'game_gs_title_80020F54'
TITLE_CURSOR_UNIT = 'game_menu_r50_80102F38_o3'
TITLE_CURSOR_READER = {
    'menuGetCursor': Signature(Scalar('i32'), (Scalar('i32'),)),
    'windowSearchID': Signature(Scalar('ptr'), (Scalar('i32'),)),
}
TITLE_MENU_CALL = re.compile(
    r'^( +)(%[-.\w]+) = call i32 \(i32, i32, ptr, i32, i32, i32, \.\.\.\) @menuOpenCustom'
    r'\(i32 noundef 170, (i32 noundef %[-.\w]+), (ptr noundef %[-.\w]+), '
    r'i32 noundef 0, i32 noundef 1, i32 noundef 0\)( #\d+)$', re.M)


def normalize_title_menu(text):
    function, = (body for body in FUNCTION.finditer(text) if re.match(r'^define .*?@titleMenuMain\(', body[0]))
    native = 'i32 (i32, i32, ptr, i32, i8, i32, ...) @menuOpenCustom'

    def typed_call(site):
        indent, result, active, data, attributes = site.groups()
        return (f'{indent}call void @orre_gc6e01_title_menu_requested()\n'
                f'{indent}{result} = call {native}(i32 noundef 170, {active}, {data}, '
                f'i32 noundef 0, i8 noundef zeroext 1, i32 noundef 0){attributes}\n'
                f'{indent}call void @orre_gc6e01_title_menu_result(i32 {result})')

    body, calls = TITLE_MENU_CALL.subn(typed_call, function[0])
    text = text[:function.start()] + body + text[function.end():]
    declaration = r'^declare dso_local i32 @menuOpenCustom\(i32 noundef, \.\.\.\)( #\d+)$'
    text, declarations = re.subn(declaration, r'declare dso_local i32 @menuOpenCustom(i32, i32, ptr, i32, i8 zeroext, i32, ...)\1',
                                text, flags=re.M)
    if (calls, declarations) != (1, 1) or len(re.findall(r'@menuOpenCustom\(', text)) != 2:
        raise ValueError('GC6E01のタイトルメニュー0xAAの呼出ABIが一致しません')
    return text + ('\ndeclare void @orre_gc6e01_title_menu_requested()\n'
                   'declare void @orre_gc6e01_title_menu_result(i32)\n')


def trace_title_cursor(text):
    header = r'define dso_local void @menuCursorNormal\(ptr noundef %window\) #\d+ \{'
    function, = (body for body in FUNCTION.finditer(text) if re.fullmatch(header, body[0].splitlines()[0]))
    body, begin = re.subn(r'^entry:$', r'entry:\n  %orre.title.cursor = call i32 @orre_gc6e01_title_cursor(ptr %window)',
                          function[0], count=1, flags=re.M)
    body, end = re.subn(r'^  ret void$', r'  call void @orre_gc6e01_title_cursor_changed(ptr %window, i32 %orre.title.cursor)'
                        r'\n  ret void', body, flags=re.M)
    if (begin, end) != (1, 1):
        raise ValueError('GC6E01のタイトル選択位置を測る開始または終了箇所が一致しません')
    text = text[:function.start()] + body + text[function.end():]
    return text + ('\ndeclare i32 @orre_gc6e01_title_cursor(ptr)\n'
                   'declare void @orre_gc6e01_title_cursor_changed(ptr, i32)\n')


MATH_UNIT = 'game_hero_move'
MATH_ALIASES = {'sin__c991': 'sin', 'cos__c1025': 'cos'}
MATH_ABI = Signature(Scalar('double'), (Scalar('double'),))


def normalize_hero_trig(text):
    for alias, target in MATH_ALIASES.items():
        refs = re.findall(r'^.*@' + alias + r'\b.*$', text, re.M)
        declarations = [line for line in refs if line.startswith('declare ')]
        calls = [line for line in refs if re.match(r'^ +%[-.\w]+ = call double ', line)]
        if (len(refs) != 2 or len(declarations) != 1 or len(calls) != 1 or
                target in re.findall(r'^declare .*?@(\w+)\(', text, re.M) or
                any(parse_signature(line) != (alias, MATH_ABI) for line in refs)):
            raise ValueError('固定版の主人公移動の三角関数ABIが一致しません: ' + alias)
    return replace_symbols(text, MATH_ALIASES)


def separate_mixed_calls(unit, text, rows):
    original = MIXED_ALIASES[unit]
    choices = {source: (alias, expected) for alias, caller, expected, source, _ in rows
               if caller == unit and alias.startswith(original + '_')}
    count = defaultdict(int)
    declarations = (signature.declaration(alias) for signature, (alias, _) in choices.items())
    declaration = re.compile(r'^declare .*?@' + original + r'\(.*$', re.M)
    text, declared = declaration.subn('\n'.join(declarations), text)

    def typed_call(line):
        fixed = re.sub(r'\([^()]*\) (?=@' + original + r'\()', '', line[0], count=1)
        if 'call ' not in fixed:
            raise ValueError('GC6E01の別名が直接呼び出しではありません: ' + original)
        _, signature = parse_signature(fixed)
        if signature not in choices:
            raise ValueError('GC6E01の混在する呼出ABIが一致しません: ' + original)
        alias, _ = choices[signature]
        count[alias] += 1
        return fixed.replace('@' + original + '(', '@' + alias + '(')

    text = re.sub(r'^.*@' + original + r'\b.*$', typed_call, text, flags=re.M)
    if declared != 1 or count != dict(choices.values()):
        raise ValueError('GC6E01の混在する呼出件数が一致しません: ' + original)
    return text


def rewrite_callers(units):
    rows = tuple(specs())
    by_unit, definitions = defaultdict(list), defaultdict(list)
    targets = {alias.rsplit('__c', 1)[0] for alias, *_ in rows} | TITLE_CURSOR_READER.keys()
    pattern = re.compile(r'^define .*?@(' + '|'.join(sorted(targets)) + r')\(')
    for unit, text in units:
        if unit == TITLE_MENU_UNIT:
            text = normalize_title_menu(text)
        if unit == TITLE_CURSOR_UNIT:
            by_unit[unit] = text = trace_title_cursor(text)
        if unit in MIXED_ALIASES:
            text = separate_mixed_calls(unit, text, rows)
        if unit == MATH_UNIT:
            by_unit[unit] = text = normalize_hero_trig(text)
        if unit in {row[1] for row in rows}:
            by_unit[unit] = text
        for line in text.splitlines():
            if found := pattern.match(line):
                target = found[1]
                if target == VARIADIC:
                    if ', ...)' not in line:
                        raise ValueError('固定版メニューの可変引数が一致しません')
                    line = line.replace(', ...)', ')', 1)
                definitions[target].append(parse_signature(line)[1])

    if any(definitions[name] != [signature] for name, signature in TITLE_CURSOR_READER.items()):
        raise ValueError('GC6E01のタイトル選択位置の取得ABIが一致しません')

    declarations, wrappers = {}, {}
    for alias, unit, expected, source, destination in rows:
        target = alias.rsplit('__c', 1)[0]
        if definitions[target] != [destination]:
            raise ValueError('GC6E01の別名の提供元ABIが一致しません: ' + alias)
        text = by_unit[unit]
        reference = re.compile(r'@' + alias + r'\b')
        declaration = re.compile(r'^declare .*?@' + alias + r'\(.*$', re.M)
        text, declared = declaration.subn(source.declaration(alias), text)
        count = 0

        def replace_calls(function):
            nonlocal count
            body = function[0]
            if not reference.search(body):
                return body
            def replace_line(line):
                nonlocal count
                original = line[0]
                fixed = re.sub(r'\([^()]*\) (?=@' + alias + r'\()', '', original, count=1)
                if 'call ' not in fixed or parse_signature(fixed) != (alias, source):
                    raise ValueError('GC6E01の別名の呼出ABIが一致しません: ' + alias)
                if alias in POINTER_ALIASES:
                    verify_pointer_uses(alias, body, fixed, source, destination)
                if source.result.kind != 'void' and destination.result.kind == 'void':
                    result = re.match(r'\s*(%[-\w.$]+) = call ', fixed)
                    if not result or len(re.findall(re.escape(result[1]) + r'(?![-\w.$])', body)) != 1:
                        raise ValueError('GC6E01の別名で未確認の戻り値が使われています: ' + alias)
                count += 1
                return fixed
            return re.sub(r'^.*@' + alias + r'\b.*$', replace_line, body, flags=re.M)

        text = FUNCTION.sub(replace_calls, text)
        if declared != 1 or count != expected or len(reference.findall(text)) != 1 + expected:
            raise ValueError('GC6E01の別名の呼出箇所が一致しません: ' + alias)
        by_unit[unit] = text
        declaration, body = wrapper(alias, source, destination)
        declarations[target] = declaration
        if alias in wrappers and wrappers[alias] != body:
            raise ValueError('GC6E01の別名の呼出ABIが単位間で一致しません: ' + alias)
        wrappers[alias] = body
    return by_unit, '\n'.join(['@orre_guest_base = external global i64', *declarations.values(), *wrappers.values()]) + '\n'


def build_g1_aliases(units, directory, compiler):
    def inputs():
        for unit, (path, digest) in units.items():
            data = path.read_bytes()
            if hashlib.sha256(data).hexdigest() != digest:
                raise ValueError('GC6E01の別名照合対象IRが一致しません: ' + unit)
            yield unit, data.decode('utf-8')

    callers, assembly = rewrite_callers(inputs())
    output = directory / 'g1-aliases'
    output.mkdir(exist_ok=True)

    def compile_ir(name, text):
        path = output / (name + '.ll')
        path.write_text(text, encoding='utf-8')
        obj = path.with_suffix('.o')
        subprocess.run([*compiler, '--no-default-config', '--target=arm64-apple-ios17.4.0',
                        '-Wno-override-module', '-O2', '-c', path, '-o', obj], check=True)
        return obj

    return {unit: compile_ir(unit, text) for unit, text in callers.items()}, compile_ir('bindings', assembly)

"""Explicit calling conventions for block-scope declarations reached by GC6E01 G1."""
from collections import defaultdict
import hashlib
import re
import subprocess

from extra_data import split_top
from function_providers import FUNCTION
from symbol_bindings import Scalar, Signature, parse_signature

# Each row fixes the caller unit, number of calls, and the two scalar ABIs.
# A dash in a scalar separates its extension attribute from its LLVM type.
ROWS = """
    floorRequestChange__c916 game_gs_title_80020F54 1 i32 i32 => void i32
    fn_80005748__c1286 game_gs_title_80020F54 1 i32 => i32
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
POINTER_ROWS = """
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
POINTER_ALIASES = frozenset(line.split()[0] for line in POINTER_ROWS.strip().splitlines())
VARIADIC = 'menuOpenCustom'
PLAYTIME = 'fn_80005748'
UNSIGNED_CONVERSION = '__cvt_fp2unsigned'



def abi(words):
    def scalar(word):
        extension, _, kind = word.rpartition('-')
        return Scalar(kind, extension)
    result, *arguments = map(scalar, words.split())
    return Signature(result, tuple(arguments))


def specs():
    for row in (ROWS.rstrip() + POINTER_ROWS).strip().splitlines():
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


def verify_pointer_uses(alias, body, call, source, destination):
    if source.result.kind == 'ptr' and destination.result.kind != 'ptr':
        result = re.match(r'\s*(%[-.\w]+) = call ', call)
        if not result:
            raise ValueError('GC6E01の数値として使う戻り値を確認できません: ' + alias)
        reference = re.compile(re.escape(result[1]) + r'(?![-.\w])')
        assignment = re.compile(r'^\s*' + re.escape(result[1]) + r' = ')
        uses = [line for line in body.splitlines() if reference.search(line) and not assignment.match(line)]
        cast = r' +%[-.\w]+ = ptrtoint ptr ' + re.escape(result[1]) + r' to i32'
        if not uses or any(not re.fullmatch(cast, line) for line in uses):
            raise ValueError('GC6E01の数値がポインターとして使われています: ' + alias)

    parameters = re.search('@' + alias + r'\((.*)\)(?: #\d+)?$', call)
    arguments = split_top(parameters[1])
    for original, expected, param in zip(source.arguments, destination.arguments, arguments, strict=True):
        if (original.kind == 'ptr') == (expected.kind == 'ptr'):
            continue
        value = param.split()[-1]
        if original.kind == 'i32' and value == '0':
            continue
        definition = re.search(r'^ +' + re.escape(value) + r' = (.*)$', body, re.M)
        if definition and original.kind == 'i32':
            # Null, a big-endian guest word read from memory, or the attestation
            # address returned by gamedataGetStatus with selector 1.
            logical = re.fullmatch(r'or i32 (%[-.\w]+), 0', definition[1])
            if logical and re.search(r'^ +' + re.escape(logical[1]) + r' = call i32 @llvm\.bswap\.i32\(i32 ', body, re.M):
                continue
            if alias.startswith('pokemonCreate__c') and re.fullmatch(
                    r'call i32 @gamedataGetStatus__c(?:1563|1661)\(i32 noundef 0, i32 noundef 1\) #\d+', definition[1]):
                continue
        if definition and original.kind == 'ptr':
            pointer = re.fullmatch(r'inttoptr i64 (%[-.\w]+) to ptr', definition[1])
            if pointer and re.search(r'^ +' + re.escape(pointer[1]) +
                                     r' = select i1 %[-.\w]+, i64 0, i64 %[-.\w]+$', body, re.M):
                continue
        raise ValueError('GC6E01の別名のゲストポインター引数を確認できません: ' + alias)


def rewrite_callers(units):
    rows = tuple(specs())
    by_unit, definitions = defaultdict(list), defaultdict(list)
    targets = {alias.rsplit('__c', 1)[0] for alias, *_ in rows}
    pattern = re.compile(r'^define .*?@(' + '|'.join(sorted(targets)) + r')\(')
    for unit, text in units:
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

    declarations, wrappers = {}, []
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
        wrappers.append(body)
    return by_unit, '\n'.join(['@orre_guest_base = external global i64', *declarations.values(), *wrappers]) + '\n'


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

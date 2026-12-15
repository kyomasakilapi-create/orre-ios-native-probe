"""Explicit calling conventions for block-scope declarations reached by GC6E01 G1."""
from collections import defaultdict
import hashlib
import re
import subprocess

from function_providers import FUNCTION
from symbol_bindings import Scalar, Signature, parse_signature

# Each row fixes the caller unit, number of calls, and the two scalar ABIs.
# A dash in a scalar separates its extension attribute from its LLVM type.
ROWS = """
    floorRequestChange__c916 game_gs_title_80020F54 1 i32 i32 => void i32
    fn_80005748__c1286 game_gs_title_80020F54 1 i32 => float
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
VARIADIC = 'menuOpenCustom'
PLAYTIME = 'fn_80005748__c1286'


def abi(words):
    def scalar(word):
        extension, _, kind = word.rpartition('-')
        return Scalar(kind, extension)
    result, *arguments = map(scalar, words.split())
    return Signature(result, tuple(arguments))


def specs():
    for row in ROWS.strip().splitlines():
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
        if before.kind == 'i32' and after.kind == 'ptr':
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
        elif alias == PLAYTIME and before.kind == 'float' and after.kind == 'i32':
            # The title passes playtime's float bits in the message argument array.
            operation = f'bitcast float {value} to i32'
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

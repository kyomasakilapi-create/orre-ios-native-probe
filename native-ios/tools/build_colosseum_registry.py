"""GC6E01の一意な静的関数だけを、原作アドレスから呼べる表へ登録する。"""
import argparse
from collections import defaultdict
import hashlib
import json
from pathlib import Path
import re
import subprocess

from audit_colosseum_link import prepared_objects
from colosseum_symbol_refs import rel_ranges
from function_providers import definitions
from prepare_static_link import COLOSSEUM_UNRESOLVED
from static_source_plan import source_plan
from symbol_bindings import parse_signature, word_signature
from xd_static_tools import compiler, compiler_include


def registry_source(entries):
    lines = ['#include "function_dispatch.h"', '#ifdef __APPLE__', '#define ORRE_LABEL(n) "_" n',
             '#else', '#define ORRE_LABEL(n) n', '#endif']
    table = []
    for address, (name, signature) in entries.items():
        if not re.fullmatch(r'[-\w.$]+', name):
            raise ValueError('C登録表に未対応のネイティブ名があります: ' + name)
        identifier = 'f_' + hashlib.sha256(name.encode()).hexdigest()[:24]
        lines.append(f'extern void {identifier}(void) __asm__(ORRE_LABEL({json.dumps(name)}));')
        floating = None
        if (signature.result.kind == 'void' and not signature.arguments) or (
                any(arg.kind in ('float', 'double') for arg in signature.arguments)):
            floating = ''.join({'float': 'f', 'double': 'd'}.get(arg.kind, 'i') for arg in signature.arguments)
        words = word_signature(signature)
        table.append(f'  {{ UINT32_C({address}), {identifier}, {json.dumps(name)}, '
                     f'{json.dumps(floating) if floating is not None else "NULL"}, {json.dumps(words) if words else "NULL"} }},')
    lines.extend(['const OrreFunctionEntry orre_colosseum_functions[] = {', *table, '};',
                  'const size_t orre_colosseum_function_count =',
                  '    sizeof(orre_colosseum_functions) / sizeof(orre_colosseum_functions[0]);'])
    return '\n'.join(lines) + '\n'


def build(root, clang=None):
    root = root.resolve()
    directory = root / 'build'
    build_dir = directory / 'native-port-colosseum-pin/build'
    raw = directory / 'native-ios-colosseum-audit'
    prepared = directory / 'native-ios-colosseum-link-prepared'
    manifest = json.loads((prepared / 'manifest.json').read_text(encoding='utf-8'))
    units = source_plan(build_dir)
    objects = prepared_objects(root, [row['unit'] for row in units])
    provenance = {row['単位']: row for row in manifest['単位別']}
    placements = rel_ranges(build_dir)

    candidates = defaultdict(set)
    metadata = {}
    uses = set()
    unsupported = set()
    for row, path in zip(units, objects, strict=True):
        unit, src = row['unit'], row['srcpath']
        original = raw / unit / 'ios.ll'
        if hashlib.sha256(original.read_bytes()).hexdigest() != provenance[unit]['元IRのSHA256']:
            raise ValueError('元IRのハッシュが一致しません: ' + unit)
        ir = path.with_suffix('.ll').read_bytes()
        if hashlib.sha256(ir).hexdigest() != provenance[unit]['生成IRのSHA256']:
            raise ValueError('リンク対象IRのハッシュが一致しません: ' + unit)
        report = json.loads((original.parent / 'rewrite.json').read_text(encoding='utf-8'))
        table = Path(row['syms'])
        if table not in metadata:
            metadata[table] = json.loads(table.read_text(encoding='utf-8'))
        addresses = {**metadata[table]['funcs'], **report['funcaddr'], **report['localfn'], **report['cxxfn']}
        if unit == 'game_main':
            addresses['colo_game_main'] = addresses['main']
        regions = placements[src.split('/')[1]] if src.startswith('rel/') else ((0x80003100, 0x81800000),)
        uses.update(report['funcaddr'].values())
        for definition in definitions(unit, ir.decode('utf-8')):
            name = definition.name
            address = addresses.get(name, 0)
            if name in COLOSSEUM_UNRESOLVED or address & 3 or not any(start <= address < end for start, end in regions):
                continue
            try:
                _, signature = parse_signature(definition.header)
            except ValueError:
                unsupported.add(address)
                continue
            candidates[address].add((name, signature))
    unique = {address: next(iter(names)) for address, names in sorted(candidates.items())
              if len(names) == 1 and address not in unsupported}
    dol = {address: definition for address, definition in unique.items() if address < 0x81800000}
    if dol.get(0x800055E0, (None,))[0] != 'colo_game_main':
        raise ValueError('固定版GC6E01のゲーム入口を登録できません')
    # RELの候補はローダーと生存期間を照合するまで、実行用の表へ入れない。
    output = directory / 'native-ios-colosseum-registry'
    output.mkdir(exist_ok=True)
    source = output / 'function_registry.c'
    source.write_text(registry_source(dol), encoding='utf-8')
    clang = compiler(root, clang)
    subprocess.run([*clang, '--no-default-config', '--target=arm64-apple-ios17.4.0', '-ffreestanding', '-nostdinc',
                    '-isystem', str(compiler_include(clang)), '-I' + str(Path(__file__).resolve().parents[1] / 'core'),
                    '-O2', '-c', str(source), '-o', str(output / 'function_registry.o')], check=True)

    summary = {'disc_id': 'GC6E01', 'dol_entries': len(dol), 'rel_candidates': len(unique) - len(dol),
               'ambiguous_addresses': sorted(address for address, names in candidates.items() if len(names) > 1),
               'unsupported_addresses': sorted(unsupported), 'address_refs_without_provider': sorted(uses - unique.keys())}
    (root / 'reports/colosseum-function-registry.json').write_text(json.dumps(summary, indent=2) + '\n', encoding='utf-8')
    print(f'GC6E01: DOL登録 {len(dol)}、REL候補 {summary["rel_candidates"]}、未登録の関数アドレス参照 {len(uses - unique.keys())}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', required=True, type=Path)
    parser.add_argument('--clang', help='Clangのコマンド。例: zig clang')
    args = parser.parse_args()
    build(args.root, args.clang)

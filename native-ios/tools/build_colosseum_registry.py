"""GC6E01の一意な静的関数だけを、原作アドレスから呼べる表へ登録する。"""
import argparse
from collections import defaultdict
import hashlib
import json
from pathlib import Path
import re
import subprocess

from audit_colosseum_link import prepared_objects
from build_extra_pool import HSD_CLASS_DUPLICATE
from colosseum_error_abi import (CALLBACK, CALLBACK_ADDRESS, CALLBACK_TYPE, DECREMENTER_ABI,
                                 DECREMENTER_ADDRESS, DECREMENTER_HANDLER, UNIT as CALLBACK_UNIT)
from colosseum_boot_callbacks import (BOOT_CALLBACKS, SITE_UNITS, check_boot_callbacks,
                                      check_boot_data_tables, check_boot_registration_sites)
from colosseum_symbol_refs import rel_layouts
from function_providers import definitions
from static_source_plan import source_plan
from symbol_bindings import parse_signature, word_signature
from xd_static_tools import compiler, compiler_include

LABEL_LINES = ('#ifdef __APPLE__', '#define ORRE_LABEL(n) "_" n', '#else', '#define ORRE_LABEL(n) n', '#endif')


def rel_disc_fingerprints(path, modules):
    # chasem-dev/pkmn-colosseum c2684d5dfc059603c7cb4c0063a9c383b5de8111
    # config/GC6E01/build.sha1 はディスクを読まずに取得できる固定版の識別子。
    source = path.read_bytes()
    source_hash = hashlib.sha256(source).hexdigest()
    if source_hash != 'b93a2376ddcf56a73e71474324202ab7ae068d1bfe0efc3c70fc830b6bb6b5fe':
        raise ValueError('固定版GC6E01のディスクハッシュ一覧が一致しません')
    entries = {}
    for line in source.decode('ascii').splitlines():
        if line.endswith('/main.dol'):
            continue
        entry = re.fullmatch(r'([0-9a-f]{40})  build/GC6E01/([A-Za-z0-9_]+)/\2\.rel', line)
        if not entry or entry[2] in entries:
            raise ValueError('固定版GC6E01のRELハッシュ行が不正です')
        entries[entry[2]] = entry[1]
    if entries.keys() != modules.keys() or len(set(entries.values())) != len(entries):
        raise ValueError('固定版GC6E01のREL配置とハッシュ一覧が一致しません')
    return source_hash, entries


def declare_function(lines, name):
    if not re.fullmatch(r'[-\w.$]+', name):
        raise ValueError('C登録表に未対応のネイティブ名があります: ' + name)
    identifier = 'f_' + hashlib.sha256(name.encode()).hexdigest()[:24]
    lines.append(f'extern void {identifier}(void) __asm__(ORRE_LABEL({json.dumps(name)}));')
    return identifier


def registry_source(entries):
    lines = ['#include "function_dispatch.h"', *LABEL_LINES]
    table = []
    for address, (name, signature) in entries.items():
        identifier = declare_function(lines, name)
        floating = None
        if signature and ((signature.result.kind == 'void' and not signature.arguments) or
                any(arg.kind in ('float', 'double') for arg in signature.arguments)):
            floating = ''.join({'float': 'f', 'double': 'd'}.get(arg.kind, 'i') for arg in signature.arguments)
        words = word_signature(signature) if signature else None
        table.append(f'  {{ UINT32_C({address}), {identifier}, {json.dumps(name)}, '
                     f'{json.dumps(floating) if floating is not None else "NULL"}, {json.dumps(words) if words else "NULL"} }},')
    lines.extend(['const OrreFunctionEntry orre_colosseum_functions[] = {', *table, '};',
                  'const size_t orre_colosseum_function_count =',
                  '    sizeof(orre_colosseum_functions) / sizeof(orre_colosseum_functions[0]);'])
    return '\n'.join(lines) + '\n'


def rel_layout_source(layouts):
    lines = ['#include "colosseum_rel_layout.h"']
    entries = []
    for layout in layouts:
        name = f'sections_{layout["id"]}'
        lines.append(f'static const OrreGc6e01RelSection {name}[] = {{')
        lines.extend(f'  {{ UINT32_C({offset}), UINT32_C({size}) }},'
                     for offset, size in layout['sections'])
        lines.append('};')
        words = ', '.join(f'UINT32_C({layout[key]})' for key in ('id', 'base', 'size', 'bss', 'bss_size'))
        addresses = ', '.join(f'UINT32_C({address})' for address in layout['entry_addresses'])
        digest = ', '.join(f'0x{byte:02x}' for byte in bytes.fromhex(layout['disc_sha1']))
        entries.append(f'  {{ {words}, {name}, sizeof({name}) / sizeof({name}[0]), '
                       f'{{ {addresses} }}, {{ {digest} }} }},')
    lines.extend(['const OrreGc6e01RelLayout orre_gc6e01_rel_layouts[] = {', *entries, '};',
                  'const size_t orre_gc6e01_rel_layout_count =',
                  '    sizeof(orre_gc6e01_rel_layouts) / sizeof(orre_gc6e01_rel_layouts[0]);'])
    return '\n'.join(lines) + '\n'


def rel_functions_source(layouts):
    lines = ['#include "colosseum_rel_runtime.h"', *LABEL_LINES]
    initializers = []
    for index, layout in enumerate(layouts):
        entries = []
        for candidate in layout['candidates']:
            name, address = candidate['symbol'], candidate['address']
            identifier = declare_function(lines, name)
            entries.append(f'{{ UINT32_C({address}), {identifier}, {json.dumps(name)}, "", "v" }}')
        if len(entries) != 3:
            raise ValueError('固定版GC6E01のREL入口の数が不正です')
        initializers.append(f'  {{ &orre_gc6e01_rel_layouts[{index}], {{ {", ".join(entries)} }} }},')
    lines.extend(['const OrreGc6e01RelModule orre_gc6e01_rel_modules[] = {', *initializers, '};',
                  'const size_t orre_gc6e01_rel_module_count =',
                  '    sizeof(orre_gc6e01_rel_modules) / sizeof(orre_gc6e01_rel_modules[0]);'])
    return '\n'.join(lines) + '\n'


def retained_dol_registry(entries, live_symbols):
    # The first native link discovers direct reachability. The original game
    # registers these callbacks as guest words, so keep explicit relocations in
    # the final table even if nm omits a callback from that discovery link.
    required = BOOT_CALLBACKS.keys() | {0x800055E0, CALLBACK_ADDRESS, DECREMENTER_ADDRESS}
    missing = sorted(address for address in required if entries[address][0] not in live_symbols)
    retained = {address: row for address, row in entries.items() if address in required or row[0] in live_symbols}
    return retained, missing


def build(root, clang=None, output=None, *, live_symbols=None):
    root = root.resolve()
    directory = root / 'build'
    build_dir = directory / 'native-port-colosseum-pin/build'
    raw = directory / 'native-ios-colosseum-audit'
    prepared = directory / 'native-ios-colosseum-link-prepared'
    prepared_manifest = (prepared / 'manifest.json').read_bytes()
    manifest = json.loads(prepared_manifest)
    units = source_plan(build_dir)
    if SITE_UNITS - {row['unit'] for row in units}:
        raise ValueError('GC6E01の起動コールバックを登録する単位が不足しています')
    check_boot_data_tables(build_dir)
    objects = prepared_objects(root, [row['unit'] for row in units])
    provenance = {row['単位']: row for row in manifest['単位別']}
    modules = {row['name']: row for row in rel_layouts(build_dir)}
    fingerprint_source, fingerprints = rel_disc_fingerprints(directory / 'decomp/config/GC6E01/build.sha1', modules)

    candidates = defaultdict(set)
    module_candidates = defaultdict(set)
    metadata = {}
    uses = set()
    unsupported = set()
    for row, path in zip(units, objects, strict=True):
        unit, src = row['unit'], row['srcpath']
        original = raw / unit / 'ios.ll'
        original_ir = original.read_bytes()
        if hashlib.sha256(original_ir).hexdigest() != provenance[unit]['元IRのSHA256']:
            raise ValueError('元IRのハッシュが一致しません: ' + unit)
        if unit in SITE_UNITS:
            check_boot_registration_sites(unit, original_ir.decode('utf-8'))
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
        module = src.split('/')[1] if src.startswith('rel/') else None
        regions = modules[module]['executable'] if module else ((0x80003100, 0x81800000),)
        uses.update(report['funcaddr'].values())
        for definition in definitions(unit, ir.decode('utf-8')):
            name = definition.name
            address = addresses.get(name, 0)
            if address & 3 or not any(start <= address <= end - 4 for start, end in regions):
                continue
            try:
                _, signature = parse_signature(definition.header)
            except ValueError:
                if (unit, name, address) != (CALLBACK_UNIT, CALLBACK, CALLBACK_ADDRESS) or not CALLBACK_TYPE.match(definition.header):
                    unsupported.add(address)
                    continue
                # 型付きOS例外ディスパッチだけがこの可変引数関数を呼び出す。
                signature = None
            # Both HSD compilation units cover this initializer at the same
            # guest address. Keep the validated fixed retail body in the table.
            if (unit, name, address) == HSD_CLASS_DUPLICATE:
                if word_signature(signature) != 'v':
                    raise ValueError('GC6E01 HSDクラス初期化の予備定義とABIが一致しません')
                continue
            candidates[address].add((name, signature))
            if module:
                module_candidates[module].add(address)
    unique = {address: next(iter(names)) for address, names in sorted(candidates.items())
              if len(names) == 1 and address not in unsupported}
    dol = {address: definition for address, definition in unique.items() if address < 0x81800000}
    main = dol.get(0x800055E0)
    if not main or main[0] != 'colo_game_main' or not main[1] or word_signature(main[1]) != 'iip':
        raise ValueError('固定版GC6E01のゲーム入口またはABIを登録できません')
    if dol.get(CALLBACK_ADDRESS) != (CALLBACK, None):
        raise ValueError('固定版GC6E01の例外処理入口を登録できません')
    if dol.get(DECREMENTER_ADDRESS) != (DECREMENTER_HANDLER, DECREMENTER_ABI):
        raise ValueError('固定版GC6E01のDecrementer例外処理入口を登録できません')
    all_dol_entries = len(dol)
    check_boot_callbacks(dol)
    absent_from_discovery = []
    if live_symbols is not None:
        dol, absent_from_discovery = retained_dol_registry(dol, live_symbols)
        check_boot_callbacks(dol)
        if absent_from_discovery:
            print('GC6E01 予備リンクの記号一覧にない起動関数: ' +
                  ', '.join(f'{address:08x}/{dol[address][0]}' for address in absent_from_discovery))
    # REL入口はDOL関数表から分け、実行時はロード済みのモジュールだけを検索する。
    for name, layout in modules.items():
        entries = {unique[address][0]: address for address in module_candidates[name] & unique.keys()
                   if word_signature(unique[address][1]) == 'v'}
        required = [f'{name}__{entry}' for entry in ('prolog', 'epilog', 'unresolved')]
        if entries.keys() != set(required) or len(module_candidates[name]) != len(required):
            raise ValueError('固定版GC6E01のREL入口と関数型が一致しません: ' + name)
        layout['entry_addresses'] = [entries[symbol] for symbol in required]
        layout['candidates'] = [{'address': entries[symbol], 'symbol': symbol} for symbol in required]
        layout['disc_sha1'] = fingerprints[name]
    rel_manifest = {'disc_id': 'GC6E01', 'prepared_manifest_sha256': hashlib.sha256(prepared_manifest).hexdigest(),
                    'disc_fingerprints_source_sha256': fingerprint_source,
                    'modules': list(modules.values())}
    summary_path = output / 'summary.json' if output else root / 'reports/colosseum-function-registry.json'
    output = output or directory / 'native-ios-colosseum-registry'
    output.mkdir(parents=True, exist_ok=True)
    clang = compiler(root, clang)
    core = Path(__file__).resolve().parents[1] / 'core'
    flags = [*clang, '--no-default-config', '--target=arm64-apple-ios17.4.0', '-ffreestanding', '-nostdinc',
             '-isystem', str(compiler_include(clang)), '-I' + str(core), '-O2']
    for name, generated in (('function_registry', registry_source(dol)),
                            ('rel_layouts', rel_layout_source(modules.values())),
                            ('rel_functions', rel_functions_source(modules.values()))):
        source = output / (name + '.c')
        source.write_text(generated, encoding='utf-8')
        subprocess.run([*flags, '-c', source, '-o', source.with_suffix('.o')], check=True)

    summary = {'disc_id': 'GC6E01', 'dol_entries': len(dol), 'all_dol_candidates': all_dol_entries,
               'boot_callbacks_checked': len(BOOT_CALLBACKS), 'boot_callbacks_missing': 0,
               'required_addresses_absent_from_discovery': absent_from_discovery,
               'rel_candidates': len(unique) - all_dol_entries,
               'ambiguous_addresses': sorted(address for address, names in candidates.items() if len(names) > 1),
               'unsupported_addresses': sorted(unsupported), 'address_refs_without_provider': sorted(uses - unique.keys())}
    (output / 'rel_candidates.json').write_text(json.dumps(rel_manifest, indent=2) + '\n', encoding='utf-8')
    summary_path.write_text(json.dumps(summary, indent=2) + '\n', encoding='utf-8')
    print(f'GC6E01: DOL登録 {len(dol)}、REL候補 {summary["rel_candidates"]}、未登録の関数アドレス参照 {len(uses - unique.keys())}')
    return summary


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', required=True, type=Path)
    parser.add_argument('--clang', help='Clangのコマンド。例: zig clang')
    parser.add_argument('--output', type=Path, help='登録表と診断の別出力先')
    args = parser.parse_args()
    build(args.root, args.clang, args.output)

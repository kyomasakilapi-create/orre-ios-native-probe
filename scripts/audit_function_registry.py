"""生成済みの固定版関数表を、素材や生成コードを公開せずに照合する。

同じ固定ソースで prepare_static_link.py と各版の関数表生成を済ませてから使う。
XDは build_symbol_bindings.py、GC6E01は build_colosseum_registry.py を使う。

    python3 scripts/audit_function_registry.py --game xd --root /tmp/xd-audit
    python3 scripts/audit_function_registry.py --game colosseum --root /tmp/gc-audit --apple-report /tmp/apple-link-report.zip

別の作業ツリーの生成物を調べるときは、生成に使った版を --source で指定する。
Appleの厳格リンク、ディスクから取得する実行時アドレス、実行時の呼出ABIは別工程。
各参照件数は参照先アドレスの集合で、表内で重複する集合がある。
"""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import zipfile


ENTRY = re.compile(r'\{\s*UINT32_C\((\d+)\),\s*f_[0-9a-f]+,')


def read_json(path):
    return json.loads(path.read_bytes())


def digest(data):
    return hashlib.sha256(data).hexdigest()


def read_entries(path, count):
    addresses = [int(match[1]) for match in ENTRY.finditer(path.read_text(encoding='utf-8'))]
    if len(addresses) != count or len(set(addresses)) != count:
        raise ValueError('生成した関数表の件数が一致しません: ' + path.name)
    return set(addresses)


def collect_units(port, game):
    if game == 'colosseum':
        from static_source_plan import source_plan
        return source_plan(port / 'build')
    build = port / 'build/xd-game'
    units = []
    for line in (build / 'build.ninja').read_text(encoding='utf-8-sig').splitlines():
        if line.startswith('  unit = '):
            units.append({'unit': line.split(' = ', 1)[1], 'syms': str(build / 'syms_main.json')})
        elif line.startswith('  srcpath = '):
            units[-1]['srcpath'] = line.split(' = ', 1)[1]
    return units


def references_summary(addresses, entries):
    return {'対象': len(addresses), '登録済み': len(addresses & entries),
            '未登録': [f'0x{address:08X}' for address in sorted(addresses - entries)]}


def literal_arguments(report, game, units, native_entries, synthetic_entries):
    title = 'XD' if game == 'xd' else 'コロシアム'
    ios = report['IR'][title]['段階別']['ios']
    total = ios['集計'].get('literal_ptr_argument', 0)
    rows = ios['詳細または例'].get('literal_ptr_argument', [])
    if ios['ファイル数'] != len(units) or len(rows) != total or any(row['単位'] not in units for row in rows):
        raise ValueError('32ビット定数ポインターの集計と固定版の単位一覧が一致しません')
    addresses = [int(row['論理値'], 16) for row in rows]
    entries = native_entries | synthetic_entries
    return {'対象箇所': total, '原作の関数ID': sum(address in native_entries for address in addresses),
            '独自ID': sum(address in synthetic_entries for address in addresses),
            '未登録箇所': sum(address not in entries for address in addresses),
            '未登録値': [f'0x{address:08X}' for address in sorted(set(addresses) - entries)]}


def inspect_registry(root, game, base):
    prepared = root / 'build' / (base + '-link-prepared') / 'manifest.json'
    prepared_hash = digest(prepared.read_bytes())
    if game == 'xd':
        registry = root / 'build' / (base + '-bindings')
        manifest = read_json(registry / 'manifest.json')
        if (manifest['入力マニフェストSHA256'] != prepared_hash or
                digest((registry / 'function_registry.o').read_bytes()) != manifest['関数表SHA256']):
            raise ValueError('XDの関数表とリンク準備のハッシュが一致しません')
        entries = read_entries(registry / 'function_registry.c', manifest['静的関数表'])
        counts = {'DOL': len(entries), '追加した原作ローカル関数': manifest['追加した原作ローカル関数'],
                  '曖昧な候補': len(manifest['曖昧で登録しないアドレス'])}
        return entries, counts, read_json(prepared), None
    registry = root / 'build' / (base + '-registry')
    manifest = read_json(root / 'reports/colosseum-function-registry.json')
    rel_manifest = read_json(registry / 'rel_candidates.json')
    if rel_manifest['prepared_manifest_sha256'] != prepared_hash:
        raise ValueError('GC6E01の関数表とリンク準備のハッシュが一致しません')
    dol = read_entries(registry / 'function_registry.c', manifest['dol_entries'])
    rel = read_entries(registry / 'rel_functions.c', manifest['rel_candidates'])
    if dol & rel:
        raise ValueError('DOLとRELの登録先が重複しています')
    counts = {'DOL': len(dol), 'RELモジュール': len(rel_manifest['modules']), 'REL入口': len(rel),
              '曖昧な候補': len(manifest['ambiguous_addresses']),
              '未対応の型の候補': len(manifest['unsupported_addresses'])}
    return dol | rel, counts, read_json(prepared), set(manifest['address_refs_without_provider'])


def inspect_extra(root, game, base, units, plan):
    from extra_data import ExtraPool, symbol
    if game == 'xd':
        from xd_symbol_refs import data_references
    else:
        from colosseum_symbol_refs import data_references

    class ObservedPool(ExtraPool):
        def __init__(self):
            super().__init__()
            self.known_functions = {}
            self.targets = set()

        def address(self, unit, raw_name, *reference):
            address = super().address(unit, raw_name, *reference)
            name = symbol(raw_name)
            registered = self.functions.get((unit, name))
            if (registered and registered[0] == address) or self.known_functions[unit].get(name) == address:
                self.targets.add(address)
            return address

    pool = ObservedPool()
    metadata = {}
    compiler_targets = set()
    for unit in units:
        name, symbols = unit['unit'], Path(unit['syms'])
        if symbols not in metadata:
            metadata[symbols] = read_json(symbols)
        lookup = metadata[symbols]
        work = root / 'build' / (base + '-audit') / name
        text = (work / 'arm.ll').read_text(encoding='utf-8')
        if digest(text.encode('utf-8')) != plan['inputs'][name]:
            raise ValueError('生成に使ったIRのハッシュが一致しません: ' + name)
        info = read_json(work / 'rewrite.json')
        compiler_targets.update(info.get('funcaddr', {}).values())
        arguments = (lookup, info, unit['srcpath'])
        data = data_references(*arguments) if game == 'xd' else data_references(*arguments, text)
        known = {**lookup['funcs'], **info.get('cxxfn', {}), **info.get('localfn', {})}
        pool.known_functions[name] = known
        pool.collect(name, text, {**known, **data})

    pool.finalize()
    relocation_targets = pool.targets
    pool.targets = set()
    for unit in units:
        pool.prepare(unit['unit'])
    if digest(pool.blob) != plan['sha256'] or len(pool.functions) != plan['synthetic_functions']:
        raise ValueError('追加データと関数IDの再生成結果が一致しません')
    return compiler_targets, relocation_targets, pool.targets


def colosseum_aliases(root, prepared, report_path, commit):
    from build_colosseum_aliases import BLOCK_ALIAS, bindings
    with zipfile.ZipFile(report_path) as archive:
        report = json.loads(archive.read('gc6e01-apple-sdk-link.json'))
    if (report['disc_id'] != 'GC6E01' or report['linker'] != 'Apple ld' or report['rom_input'] or
            report['source_commit'] != commit or report['compiled_units'] != len(prepared['単位別'])):
        raise ValueError('GC6E01のApple診断の固定版と単位数が一致しません')
    scopes, aliases = {}, {}
    for key in ('currently_reachable_from_entry', 'entry_and_rel_roots', 'boot_session_and_rel_roots', 'all_objects'):
        phase = report[key]
        names = {symbol.removeprefix('_') for symbol in phase['undefined_symbols']}
        if len(names) != phase['undefined_count']:
            raise ValueError('Apple診断の未解決シンボル数が一致しません')
        candidates = {name: match[1] for name in names if (match := BLOCK_ALIAS.fullmatch(name))}
        aliases.update(candidates)
        scopes[key] = (phase, candidates)

    def prepared_ir():
        for unit in prepared['単位別']:
            text = (root / unit['オブジェクト']).with_suffix('.ll').read_bytes()
            if digest(text) != unit['生成IRのSHA256']:
                raise ValueError('リンク対象IRのハッシュが一致しません: ' + unit['単位'])
            yield text.decode('utf-8')

    selected, pending = bindings(aliases, prepared_ir())
    return {'iPhoneOS SDK': report['iphoneos_sdk_version'], '範囲別': {
        key: {'未解決': phase['undefined_count'], '重複': phase['duplicate_count'],
              'ブロックスコープ別名': len(candidates), '既存の照合で接続可能': len(selected.keys() & candidates.keys()),
              '別名が未接続の理由': dict(sorted(Counter(pending[name] for name in candidates if name in pending).items()))}
        for key, (phase, candidates) in scopes.items()}}


def audit(root, game, apple_report, source, machine_report=None):
    base = 'native-ios-' + game
    sys.path.insert(0, str(source / 'native-ios/tools'))
    commit = subprocess.check_output(['git', '-C', source, 'rev-parse', 'HEAD'], text=True).strip()
    port = root / 'build' / ('native-port-' + game + '-pin')
    units = collect_units(port, game)
    native_entries, counts, prepared, recorded_misses = inspect_registry(root, game, base)
    extra_directory = root / 'build' / (base + '-extra')
    plan = read_json(extra_directory / 'plan.json')
    extra = read_entries(extra_directory / 'registry.c', plan['synthetic_functions'])
    planned = {row['unit'] for row in units}
    if (len(planned) != len(units) or native_entries & extra or
            not planned == {row['単位'] for row in prepared['単位別']} == plan['inputs'].keys()):
        raise ValueError('関数表の名前空間または生成単位が一致しません')
    compiler, relocations, instructions = inspect_extra(root, game, base, units, plan)
    entries = native_entries | extra
    if recorded_misses is not None and compiler - entries != recorded_misses:
        raise ValueError('GC6E01の未登録アドレス検査が関数表のマニフェストと一致しません')
    result = {'対象': game, '検査ツールのコミット': commit, '生成単位': len(units),
              '登録表': {**counts, '独自ID': len(extra)},
              '固定版の関数アドレス参照': references_summary(compiler, entries),
              '追加データ中の関数ポインター再配置': references_summary(relocations, entries),
              '変換時に生成した関数ポインター命令': references_summary(instructions, entries)}
    if apple_report:
        result['Apple厳格リンク'] = colosseum_aliases(root, prepared, apple_report, commit)
    if machine_report:
        result['定数ポインターの呼出し引数'] = literal_arguments(
            read_json(machine_report), game, planned, native_entries, extra)
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--root', type=Path, required=True, help='両版の静的生成で使用したリポジトリ外の作業先')
    parser.add_argument('--game', choices=('xd', 'colosseum'), required=True)
    parser.add_argument('--source', type=Path, default=Path(__file__).resolve().parents[1],
                        help='同じ固定版を生成したエンジンのソース')
    parser.add_argument('--apple-report', type=Path, help='同じGC6E01コミットのAppleリンク診断ZIP')
    parser.add_argument('--machine-report', type=Path,
                        help='固定版の32ビット定数引数を照合する機械表現監査JSON')
    args = parser.parse_args()
    if args.apple_report and args.game != 'colosseum':
        parser.error('--apple-report は GC6E01 を指定してください')
    print(json.dumps(audit(args.root.resolve(), args.game, args.apple_report, args.source.resolve(), args.machine_report),
                     ensure_ascii=False, indent=2))

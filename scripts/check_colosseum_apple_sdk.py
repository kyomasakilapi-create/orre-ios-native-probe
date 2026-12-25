"""GC6E01を一時領域で新規生成し、AppleのiPhone SDKで厳格リンクを診断する。"""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import sys


REPO = Path(__file__).resolve().parents[1]


def report_failure_location(output):
    # 固定ソースや生成IRの断片を含む行は公開ログへ転記しない。
    compiler = re.compile(r'^(.+?):(\d+):(\d+): (?:fatal )?error: (.+)$')
    python = re.compile(r'^\s+File "([^"]+)", line (\d+), in (\w+)$')
    gx = re.compile(r'ValueError: (?:照合を経ない原作GX参照があります|固定版GC6E01の照合対象GX呼び出しが不足しています): '
                    r'[A-Za-z_][\w]*(?:, [A-Za-z_][\w]*)*', re.ASCII)
    for line in output.decode('utf-8', errors='replace').splitlines():
        if re.fullmatch(r'ValueError: GC6E01 共有ABI [\w/.$-]+: [ぁ-んァ-ヶ一-龯・ー]+[。]?', line):
            print(line, flush=True)
        elif re.fullmatch(r'(?:ValueError: GC6E01の起動用コールバックが未登録または型不一致です: '
                          r'[0-9a-f]{8} [-\w.$]+ [a-zA-Z]+|'
                          r'GC6E01 予備リンクの記号一覧にない起動関数: '
                          r'[0-9a-f]{8}/[-\w.$]+(?:, [0-9a-f]{8}/[-\w.$]+)*)', line, re.ASCII):
            print(line, flush=True)
        elif gx.fullmatch(line):
            print(line, flush=True)
        elif location := compiler.match(line):
            path = Path(location[1])
            if path.is_relative_to(REPO / 'native-ios'):
                print(f'{path.relative_to(REPO)}:{location[2]}:{location[3]}: {location[4]}', flush=True)
        elif location := python.match(line):
            path = Path(location[1])
            if path.is_relative_to(REPO):
                print(f'{path.relative_to(REPO)}:{location[2]} {location[3]}', flush=True)


def link_summary(result):
    phases = ('all_objects', 'currently_reachable_from_entry', 'entry_and_rel_roots',
              'entry_and_title_roots', 'boot_services_and_rel_roots', 'boot_title_services', 'boot_title_with_extra_image',
              'boot_title_with_retained_registry', 'retail_entry_with_image', 'boot_session_and_rel_roots')
    lines = [f'{phase}: 未解決 {result[phase]["undefined_count"]}、重複 {result[phase]["duplicate_count"]}、'
             f'終了コード {result[phase]["exit_code"]}' for phase in phases if phase in result]
    if aliases := (result.get('shared_runtime') or {}).get('registry_aliases'):
        lines.append(f'関数表の可変長宣言を固定ABIへ接続: {aliases["functions"]}件、呼出し {aliases["units"]}単位')
    if scope := result.get('boot_title_with_retained_registry'):
        image = '含む' if scope.get('with_extra_image') else '別検査'
        lines.append(f'起動・タイトルのリンクで生存したDOL関数の登録: {scope["dol_entries"]}件、追加領域 {image}')
        if required := scope.get('required_addresses_absent_from_discovery'):
            lines.append('製品表に実参照で保持した起動先: ' + ', '.join(f'{address:08x}' for address in required))
    return lines


def check(root, cache, jobs, renderer_build=None, rel_zstd_headers=None):
    root, cache = root.resolve(), cache.resolve()
    if root.exists():
        raise ValueError('検査ごとに新しい作業先を指定してください')
    sdk = Path(subprocess.check_output(['xcrun', '--sdk', 'iphoneos', '--show-sdk-path'], text=True).strip())
    cxx = Path(os.environ['COLO_CLANG_INC']).parent / 'libcxx/include'
    if not (cxx / 'cstdint').is_file():
        raise ValueError('固定版Zigのlibc++ヘッダーが必要です')
    port = root / 'build/native-port-colosseum-pin'
    tools = 'native-ios/tools/'
    target = ['--game', 'colosseum', '--root', root, '--port', port]
    compile_options = [*target, '--jobs', jobs]
    prepare = ['--root', root, '--prepared', '--iphoneos-sdk', sdk]
    renderer_options = ['--renderer-build', renderer_build] if renderer_build else []
    rel_options = ['--rel-zstd-headers', rel_zstd_headers] if rel_zstd_headers else []
    steps = (
        ('固定版ソースと25 RELの準備', 'scripts/prepare_colosseum_static.py',
         ['--root', root, '--cache', cache, '--fetch']),
        ('原作IRを生成', tools + 'audit_xd_static.py', compile_options),
        ('追加データ領域を割当', tools + 'build_extra_pool.py', target),
        ('追加データを適用してiOSオブジェクトを生成', tools + 'audit_xd_static.py',
         [*compile_options, '--reuse-ir', '--extra-plan', root / 'build/native-ios-colosseum-extra', '--allow-variadic']),
        ('重複する提供元を固定', tools + 'prepare_static_link.py', ['--root', root, '--game', 'colosseum']),
        ('DOLとRELの静的入口を照合', tools + 'build_colosseum_registry.py', ['--root', root]),
        ('原作リソース管理のREL呼出しを生成', tools + 'build_colosseum_rel_hooks.py',
         ['--root', root, '--output', root / 'build/native-ios-colosseum-rel-hooks']),
        ('Apple SDKで別名の接続対象を調査', tools + 'audit_colosseum_link.py', prepare),
        ('同一ABIの別名を接続', tools + 'build_colosseum_aliases.py', ['--root', root]),
        ('共有実装を含めてApple SDKで厳格リンクを診断', tools + 'audit_colosseum_link.py',
         [*prepare, '--bindings', '--boot-providers', '--runtime-headers', sdk / 'usr/include',
          '--video-providers', '--input-providers', '--os-utilities', '--matrix-providers', '--gx-state-headers', cxx,
          *renderer_options, *rel_options]),
    )
    # Keep raw compiler/linker output on the runner. It can contain source lines.
    for label, script, options in steps:
        print(label, flush=True)
        process = subprocess.run([sys.executable, script, *map(str, options)], cwd=REPO,
                                 stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        if root.is_dir():
            (root / 'last-stage.log').write_bytes(process.stdout)
        if process.returncode:
            report_failure_location(process.stdout)
            audit_report = root / 'reports/native-ios-colosseum-static-audit.json'
            if audit_report.is_file():
                audit = json.loads(audit_report.read_text(encoding='utf-8'))
                for row in audit['単位別']:
                    if row['状態'] != 'iOSオブジェクト生成成功' and re.fullmatch(r'[a-zA-Z0-9_]+', row['単位']):
                        print('GC6E01 オブジェクト未生成: ' + row['単位'], flush=True)
            raise RuntimeError(f'{label}が終了コード {process.returncode} で停止しました。')

    suffix = ('-metal' if renderer_build else '') + ('-rel' if rel_zstd_headers else '')
    report = root / 'reports' / f'colosseum-static-link-runtime-vi-padsi-os-matrix-gxstate{suffix}.json'
    result = json.loads(report.read_text(encoding='utf-8'))
    if (result['disc_id'], result['linker'], result['compiled_units']) != ('GC6E01', 'Apple ld', 1633):
        raise RuntimeError('対象版・Apple ld・生成単位数が一致しません')
    plan = json.loads((report.parent / 'colosseum-static-plan.json').read_text(encoding='utf-8'))
    entries = json.loads((report.parent / 'colosseum-function-registry.json').read_text(encoding='utf-8'))
    result.update(source_commit=subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=REPO, text=True).strip(),
                  source_pins=plan['sources'], rel_modules=len(plan['rel_modules']),
                  dol_entries=entries['dol_entries'], rel_entries=entries['rel_candidates'], rom_input=False)
    (report.parent / 'gc6e01-apple-sdk-link.json').write_text(json.dumps(result, indent=2) + '\n', encoding='utf-8')
    print('対象 GC6E01 / iPhone SDK ' + result['iphoneos_sdk_version'])
    for line in link_summary(result):
        print(line)
    if title := result.get('entry_and_title_roots'):
        symbols = [symbol for symbol in title['undefined_symbols']
                   if re.fullmatch(r'[A-Za-z_.$][A-Za-z0-9_.$]*', symbol)]
        for symbol in symbols:
            print(f'G1 未解決シンボル {symbol}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', required=True, type=Path)
    parser.add_argument('--cache', required=True, type=Path)
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--renderer-build', type=Path)
    parser.add_argument('--rel-zstd-headers', type=Path)
    options = parser.parse_args()
    check(options.root, options.cache, options.jobs, options.renderer_build, options.rel_zstd_headers)

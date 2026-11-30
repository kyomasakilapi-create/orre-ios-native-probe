"""生成済みのXDオブジェクトを厳格にリンクし、未提供のホスト機能を列挙する。

未解決シンボルをスタブやdynamic_lookupで回避しない。アプリを生成・配布する処理ではない。
"""
import argparse
import hashlib
from collections import Counter
import json
from pathlib import Path
import re
import subprocess


def audit(root, prepared=None, bindings=None, runtime=None):
    root = Path(root).resolve()
    llvm = root / 'tools/windows/msys64/llvm-mingw/bin'
    native = Path(__file__).resolve().parents[1]
    output = root / 'build/native-ios-xd-extra'
    clang = llvm / 'clang-19.exe'
    resource = subprocess.check_output([str(clang), '--no-default-config', '-print-resource-dir'], text=True).strip()
    registry = output / 'registry.o'
    result = subprocess.run(list(map(str, [clang, '--no-default-config', '--target=arm64-apple-ios17.4.0', '-O2',
                            '-ffreestanding', '-nostdinc', '-isystem', Path(resource) / 'include',
                            '-I' + str(native / 'core'), '-c', output / 'registry.c', '-o', registry])), capture_output=True)
    (output / 'registry-build.log').write_bytes(result.stdout + result.stderr)
    if result.returncode: raise RuntimeError(result.stderr.decode('utf-8', errors='replace')[-2000:])
    report = json.loads((root / 'reports/native-ios-xd-static-audit.json').read_text(encoding='utf-8'))
    objects = {r['単位']: root / 'build/native-ios-xd-audit' / r['単位'] / 'ios.o'
               for r in report['単位別'] if r['状態'] == 'iOSオブジェクト生成成功'}
    if prepared:
        directory = Path(prepared).resolve()
        if directory != root / 'build/native-ios-xd-link-prepared': raise ValueError('固定のローカル生成フォルダーを指定してください')
        plan = json.loads((directory / 'manifest.json').read_text(encoding='utf-8'))
        if len(plan['単位別']) != len(objects) or {row['単位'] for row in plan['単位別']} != objects.keys():
            raise ValueError('準備済みの単位一覧が一致しません')
        for row in plan['単位別']:
            unit = row['単位']; obj = (root / row['オブジェクト']).resolve()
            if not obj.is_relative_to(root / 'build'): raise ValueError('build外のオブジェクトは使用しません')
            original = root / 'build/native-ios-xd-audit' / unit
            checks = [(obj, row['SHA256']), (original / 'ios.ll', row['元IRのSHA256']),
                      (original / 'ios.o', row['元オブジェクトのSHA256'])]
            if any(hashlib.sha256(path.read_bytes()).hexdigest() != expected for path, expected in checks):
                raise ValueError('準備済みの入力ハッシュが一致しません: ' + unit)
            objects[unit] = obj
    binding_objects = []
    if bindings:
        if not prepared: raise ValueError('接続コードには準備済みの入力が必要です')
        directory = Path(bindings).resolve()
        if directory != root / 'build/native-ios-xd-bindings': raise ValueError('固定のローカル接続フォルダーを指定してください')
        connections = json.loads((directory / 'manifest.json').read_text(encoding='utf-8'))
        if hashlib.sha256((Path(prepared) / 'manifest.json').read_bytes()).hexdigest() != connections['入力マニフェストSHA256']:
            raise ValueError('接続コードの入力が変わっています')
        for filename, expected in [('bindings.o', connections['追加SHA256']),
                                   ('function_registry.o', connections['関数表SHA256'])]:
            if hashlib.sha256((directory / filename).read_bytes()).hexdigest() != expected: raise ValueError('接続コードのハッシュが一致しません')
        for unit, relative in connections['置換単位'].items():
            obj = (root / relative).resolve()
            if unit not in objects or not obj.is_relative_to(directory): raise ValueError('置換オブジェクトの場所が不正です')
            if hashlib.sha256(obj.read_bytes()).hexdigest() != connections['置換ハッシュ'][unit]: raise ValueError('置換オブジェクトのハッシュが一致しません')
            objects[unit] = obj
        binding_objects.append(directory / 'bindings.o')
        binding_objects.append(directory / 'function_registry.o')
    runtime_args = []
    if runtime:
        if not bindings: raise ValueError('SDK基盤の診断には型付き接続コードも指定してください')
        directory = Path(runtime).resolve()
        if directory != root / 'build/native-ios-runtime-sdk': raise ValueError('固定のSDK基盤フォルダーを指定してください')
        sdk = json.loads((directory / 'runtime-manifest.json').read_text(encoding='utf-8'))
        library = directory / 'libOrreRuntime.a'
        if (sdk['CPU'],sdk['プラットフォーム']) != ('arm64','iOS') or hashlib.sha256(library.read_bytes()).hexdigest()!=sdk['SHA256']:
            raise ValueError('SDK基盤のCPU・形式・ハッシュが一致しません')
        runtime_args = ['-force_load',str(library)]
    # 実際の上流リンク順で渡す。強い重複定義はエラーにする。
    order = []
    for line in (root / 'build/native-port-xd-pin/build/xd-game/build.ninja').read_text(encoding='utf-8').splitlines():
        if line.startswith('  unit = '):
            name = line.split(' = ', 1)[1]
            if name in objects: order.append(objects[name])
    args = ['-arch', 'arm64', '-platform_version', 'ios', '17.4', '18.5',
            '-e', '_colo_game_main', '--error-limit=0', '-undefined', 'error',
            '-o', str(output / 'link-diagnostic'), *map(str, order), str(registry), *map(str, binding_objects), *runtime_args]
    response = output / 'link.rsp'
    response.write_text('\n'.join('"' + arg.replace('\\', '/').replace('"', '\\"') + '"' for arg in args) + '\n', encoding='utf-8')
    # lldのドライバー選択はレスポンスファイル展開より前に行われる。
    linked = subprocess.run([str(llvm / 'ld.lld.exe'), '-flavor', 'darwin', '@' + str(response)], capture_output=True)
    log = (linked.stdout + linked.stderr).decode('utf-8', errors='replace')
    label = 'native-ios-xd-link-runtime' if runtime else ('native-ios-xd-link-bound' if bindings else ('native-ios-xd-link-prepared' if prepared else 'native-ios-xd-link-diagnostic'))
    (root / 'reports' / (label + '.log')).write_text(log, encoding='utf-8')
    if 'unknown argument' in log or 'unknown file type' in log:
        raise RuntimeError('リンク診断の引数または入力形式を処理できませんでした: ' + log[:600])
    undefined = sorted({name.strip() for name in re.findall(r'error: undefined symbol: (.+)', log)})
    other = Counter(line.split('error: ', 1)[1] for line in log.splitlines() if 'error: ' in line and 'undefined symbol:' not in line)
    summary = {'段階': '既にコンパイル可能な単位と追加データ登録のリンク診断',
               '既知の提供元を明示': bool(prepared),
               '型付きの名称接続': bool(bindings),
               '自作iOS SDK基盤を追加': bool(runtime),
               '入力単位数': len(order), '追加登録オブジェクト': True, 'リンク終了コード': linked.returncode,
               '未解決シンボル数': len(undefined), '未解決シンボル': undefined,
               'その他のエラー': dict(other), '制限': ('既知の重複は明示的に解決した。OS・描画等の接続が未完成。' if prepared else 'OS・描画等の接続と重複関数の選択が未完成。') + '未解決を隠すオプションやスタブは使わない。'}
    (root / 'reports' / (label + '.json')).write_text(json.dumps(summary, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(json.dumps({k: v for k, v in summary.items() if k != '未解決シンボル'}, ensure_ascii=False, indent=2))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', required=True)
    parser.add_argument('--prepared', help='既知の提供元を明示したローカル生成フォルダー')
    parser.add_argument('--bindings', help='原作アドレスと型で確認した接続コードのフォルダー')
    parser.add_argument('--runtime', help='Macでビルドしハッシュを照合した自作SDK基盤')
    args = parser.parse_args(); audit(args.root, args.prepared, args.bindings, args.runtime)

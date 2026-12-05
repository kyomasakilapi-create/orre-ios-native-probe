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
from xd_link_categories import count_link_categories
from xd_static_tools import compiler, compiler_include, linker


def audit(root, prepared=None, bindings=None, runtime=None, clang=None, ld=None, dispatch=False, sdk=None, renderer=None):
    root = Path(root).resolve()
    if dispatch and (not bindings or runtime):
        raise ValueError('単独のディスパッチャ診断には型付き接続を指定してください。SDK基盤には同じディスパッチャが含まれます')
    native = Path(__file__).resolve().parents[1]
    output = root / 'build/native-ios-xd-extra'
    clang = compiler(root, clang)
    registry = output / 'registry.o'
    result = subprocess.run(list(map(str, [*clang, '--no-default-config', '--target=arm64-apple-ios17.4.0', '-O2',
                            '-ffreestanding', '-nostdinc', '-isystem', compiler_include(clang),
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
    fifo = False
    registry_summary = None
    if bindings:
        if not prepared: raise ValueError('接続コードには準備済みの入力が必要です')
        directory = Path(bindings).resolve()
        if directory != root / 'build/native-ios-xd-bindings': raise ValueError('固定のローカル接続フォルダーを指定してください')
        connections = json.loads((directory / 'manifest.json').read_text(encoding='utf-8'))
        fifo = bool(connections.get('FIFO接続'))
        if hashlib.sha256((Path(prepared) / 'manifest.json').read_bytes()).hexdigest() != connections['入力マニフェストSHA256']:
            raise ValueError('接続コードの入力が変わっています')
        if '関数表監査SHA256' in connections:
            registry_audit = (directory / 'registry-audit.json').read_bytes()
            if hashlib.sha256(registry_audit).hexdigest() != connections['関数表監査SHA256']:
                raise ValueError('関数表監査のハッシュが一致しません')
            indirect = json.loads(registry_audit)
            registry_summary = {
                section: {name: len(value) if isinstance(value, list) else value for name, value in indirect[section].items()}
                for section in ('DOL', '追加関数', 'REL')
            }
            registry_summary.update({
                '関数ポインター参照': {name: group['内訳'] for name, group in indirect['関数ポインター参照'].items()},
                'GSスレッド登録': indirect['GSスレッド登録']['内訳'],
            })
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
        if dispatch:
            dispatcher = directory / 'function_dispatch.o'
            if hashlib.sha256(dispatcher.read_bytes()).hexdigest() != connections['ディスパッチャSHA256']:
                raise ValueError('ディスパッチャのハッシュが一致しません')
            binding_objects.append(dispatcher)
    runtime_args = []
    fifo_runtime = False
    if runtime:
        if not bindings: raise ValueError('SDK基盤の診断には型付き接続コードも指定してください')
        directory = Path(runtime).resolve()
        if directory not in {root / 'build/native-ios-runtime-sdk', root / 'build/native-ios-runtime-fifo'}:
            raise ValueError('固定のSDK基盤フォルダーを指定してください')
        runtime_report = json.loads((directory / 'runtime-manifest.json').read_text(encoding='utf-8'))
        fifo_runtime = bool(runtime_report.get('XD FIFOアダプター'))
        if fifo_runtime and (not fifo or not sdk):
            raise ValueError('FIFOアダプターの診断にはFIFO接続とiPhone SDKが必要です')
        library = directory / 'libOrreRuntime.a'
        if (runtime_report['CPU'],runtime_report['プラットフォーム']) != ('arm64','iOS') or hashlib.sha256(library.read_bytes()).hexdigest()!=runtime_report['SHA256']:
            raise ValueError('SDK基盤のCPU・形式・ハッシュが一致しません')
        runtime_args = ['-force_load',str(library)]
    # 実際の上流リンク順で渡す。強い重複定義はエラーにする。
    order = []
    for line in (root / 'build/native-port-xd-pin/build/xd-game/build.ninja').read_text(encoding='utf-8').splitlines():
        if line.startswith('  unit = '):
            name = line.split(' = ', 1)[1]
            if name in objects: order.append(objects[name])
    args = ['-arch', 'arm64', '-platform_version', 'ios', '17.4', '18.5',
            '-e', '_colo_game_main', '-undefined', 'error']
    if sdk:
        args += ['-syslibroot', str(Path(sdk).resolve()), '-lSystem']
        if fifo_runtime:
            args += ['-lc++']
            if runtime_report.get('入力・シリアルの型照合済み関数'):
                args += ['-lobjc', '-framework', 'Foundation', '-framework', 'GameController', '-framework', 'CoreHaptics']
            if runtime_report.get('音声DMAの型照合済み関数'):
                args += ['-framework', 'AudioToolbox']
    else:
        args += ['--error-limit=0']
    args += ['-o', str(output / 'link-diagnostic'), *map(str, order), str(registry), *map(str, binding_objects), *runtime_args]
    if renderer:
        if not fifo_runtime:
            raise ValueError('Metal診断にはFIFOアダプターを含むSDK基盤が必要です')
        directory = Path(renderer).resolve()
        library = Path(json.loads((directory / 'renderer-targets.json').read_text())['library']).resolve()
        if not library.is_relative_to(directory) or library.name != 'libsms_gx.a' or not library.is_file():
            raise ValueError('Metalライブラリーの出力先が一致しません')
        glslang = sorted((directory / '_vkdeps/glslang-build').rglob('*.a'))
        required = {'libglslang.a', 'libSPIRV.a', 'libglslang-default-resource-limits.a'}
        if not required.issubset({path.name for path in glslang}):
            raise ValueError('固定シェーダー依存のライブラリーが足りません')
        args += ['-force_load', str(library), *map(str, glslang), '-lobjc']
        for name in ('Metal', 'QuartzCore', 'Foundation', 'CoreFoundation', 'CoreGraphics', 'UIKit'):
            args += ['-framework', name]
    response = output / 'link.rsp'
    response.write_text('\n'.join('"' + arg.replace('\\', '/').replace('"', '\\"') + '"' for arg in args) + '\n', encoding='utf-8')
    # lldのドライバー選択はレスポンスファイル展開より前に行われる。
    link_command = linker(root, ld) if ld or not sdk else ['xcrun', '--sdk', 'iphoneos', 'ld']
    linked = subprocess.run([*link_command, '@' + str(response)], capture_output=True)
    log = (linked.stdout + linked.stderr).decode('utf-8', errors='replace')
    label = ('native-ios-xd-link-metal' if renderer else 'native-ios-xd-link-fifo' if fifo_runtime
             else 'native-ios-xd-link-runtime' if runtime
             else 'native-ios-xd-link-dispatch' if dispatch
             else 'native-ios-xd-link-bound' if bindings else 'native-ios-xd-link-prepared' if prepared
             else 'native-ios-xd-link-diagnostic')
    (root / 'reports' / (label + '.log')).write_text(log, encoding='utf-8')
    if 'unknown argument' in log or 'unknown file type' in log:
        raise RuntimeError('リンク診断の引数または入力形式を処理できませんでした: ' + log[:600])
    undefined = {name.strip() for name in re.findall(r'error: undefined symbol: (.+)', log)}
    if sdk:
        undefined.update(re.findall(r'^\s*"([^"]+)", referenced from:', log, re.M))
    undefined = sorted(undefined)
    other = Counter(line.split('error: ', 1)[1] for line in log.splitlines() if 'error: ' in line and 'undefined symbol:' not in line)
    if sdk:
        other.update(re.findall(r'^duplicate symbol [^\n]+', log, re.M))
    if linked.returncode and not (undefined or other):
        raise RuntimeError('リンク診断が失敗し、原因を分類できませんでした: ' + log[-600:])
    summary = {'段階': '既にコンパイル可能な単位と追加データ登録のリンク診断',
               '既知の提供元を明示': bool(prepared),
               '型付きの名称接続': bool(bindings),
               '自作iOS SDK基盤を追加': bool(runtime), 'iOS libSystemを追加': bool(sdk),
               'FIFO呼出しの切替': fifo, 'XD FIFOアダプターを追加': fifo_runtime,
               'Metalライブラリーを追加': bool(renderer),
               'ディスパッチャを追加': bool(dispatch or runtime),
               '入力単位数': len(order), '追加登録オブジェクト': True, 'リンク終了コード': linked.returncode,
               '未解決シンボル数': len(undefined), '分類別未解決件数': count_link_categories(undefined), '未解決シンボル': undefined,
               'その他のエラー': dict(other), '制限': ('既知の重複は明示的に解決した。OS・描画等の接続が未完成。' if prepared else 'OS・描画等の接続と重複関数の選択が未完成。') + '未解決を隠すオプションやスタブは使わない。'}
    if registry_summary is not None:
        summary['間接呼出し'] = registry_summary
    (root / 'reports' / (label + '.json')).write_text(json.dumps(summary, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(json.dumps({k: v for k, v in summary.items() if k != '未解決シンボル'}, ensure_ascii=False, indent=2))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', required=True)
    parser.add_argument('--prepared', help='既知の提供元を明示したローカル生成フォルダー')
    parser.add_argument('--bindings', help='原作アドレスと型で確認した接続コードのフォルダー')
    parser.add_argument('--runtime', help='Macでビルドしハッシュを照合した自作SDK基盤')
    parser.add_argument('--dispatch', action='store_true', help='型付き接続に静的関数表のディスパッチャを加える')
    parser.add_argument('--clang', help='Clangのコマンド。例: zig clang')
    parser.add_argument('--linker', help='Mach-O用LLDのコマンド。例: ld64.lld')
    parser.add_argument('--iphoneos-sdk', help='Apple ldとlibSystemで診断するiPhone SDKのパス')
    parser.add_argument('--renderer-build', help='固定Metal描画部をビルドしたCMakeディレクトリー')
    args = parser.parse_args()
    audit(args.root, args.prepared, args.bindings, args.runtime, args.clang, args.linker,
          args.dispatch, args.iphoneos_sdk, args.renderer_build)

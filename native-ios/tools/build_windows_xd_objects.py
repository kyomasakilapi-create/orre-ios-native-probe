"""Generate strict-link inputs for the Windows Probe from prepared pinned XD sources."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess

from audit_xd_static import WINDOWS_OBJECT_SUCCESS, audit
from build_extra_pool import build as build_extra
from build_symbol_bindings import build as build_bindings
from prepare_static_link import prepare
from xd_static_tools import command_words, compiler, compiler_include
from xd_win64_ir import WIN64_TARGET


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def require_coff(path):
    with path.open('rb') as stream:
        if stream.read(2) != b'\x64\x86':
            raise ValueError('Windows x64 COFFが必要です: ' + path.name)


def write_response(path, arguments):
    path.write_text('\n'.join('"' + str(item).replace('\\', '/') + '"' for item in arguments) + '\n',
                    encoding='utf-8', newline='\n')


def objects_for_prelink(root, prepared):
    contents = json.loads(prepared.read_bytes())
    if contents['ターゲット'] != WIN64_TARGET or len(contents['単位別']) != 552:
        raise ValueError('Windows固定版のリンク入力が一致しません')
    objects = {}
    for row in contents['単位別']:
        path = (root / row['オブジェクト']).resolve()
        if not path.is_relative_to(root / 'build') or sha(path) != row['SHA256'] or row['単位'] in objects:
            raise ValueError('Windowsリンク入力のハッシュが一致しません: ' + row['単位'])
        require_coff(path)
        objects[row['単位']] = path
    return objects


def prelink(root, objects, linker):
    output = root / 'build/native-ios-xd-link-prepared'
    response = output / 'prelink.rsp'
    write_response(response, ['/nologo', '/machine:x64', '/nodefaultlib', '/entry:colo_game_main',
                              '/subsystem:console', '/opt:noref,noicf', '/errorlimit:0', '/demangle:no',
                              '/out:' + (output / 'prelink.exe').as_posix(), *objects.values()])
    result = subprocess.run([*linker, '@' + str(response)], capture_output=True, text=True, errors='replace')
    log = result.stdout + result.stderr
    (output / 'prelink.log').write_text(log, encoding='utf-8')
    undefined = sorted(set(re.findall(r'\berror: undefined symbol: ([^\n\r]+)', log)))
    other_errors = [line for line in log.splitlines() if 'error:' in line and 'undefined symbol:' not in line]
    if other_errors or bool(result.returncode) != bool(undefined):
        raise RuntimeError('Windows COFFリンクの未解決以外の診断があります。prelink.logを確認してください')
    # The existing binding pass uses a prefixed lookup for names read from Mach-O.
    (root / 'reports/native-ios-xd-link-prepared.json').write_text(json.dumps({
        'ターゲット': WIN64_TARGET, 'リンク終了コード': result.returncode, '未解決COFF名': undefined,
        '未解決シンボル': ['_' + name for name in undefined], '範囲': '原作552単位。ホストSDK未接続',
    }, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(f'Windows x64の原作552単位、ホストSDK接続前の未解決 {len(undefined)} 件', flush=True)


def build(root, clang, linker, jobs, reuse_ir):
    root = root.resolve()
    compiler_include(compiler(root, clang))
    (root / 'reports/windows-xd-objects.json').unlink(missing_ok=True)
    port = root / 'build/native-port-xd-pin'
    extra = root / 'build/native-ios-xd-extra'
    if not reuse_ir:
        audit(root, port, jobs, clang=clang, target=WIN64_TARGET)
        build_extra(root, port)
    compiled = audit(root, port, jobs, reuse_ir=True, extra_plan=extra, allow_variadic=True, clang=clang, target=WIN64_TARGET)
    failed = [row['単位'] for row in compiled['単位別'] if row['状態'] != WINDOWS_OBJECT_SUCCESS]
    if failed:
        raise RuntimeError('Windows COFFの生成に失敗した単位: ' + ', '.join(failed))
    prepare(root, clang, target=WIN64_TARGET)
    prepared = root / 'build/native-ios-xd-link-prepared/manifest.json'
    objects = objects_for_prelink(root, prepared)
    prelink(root, objects, linker)
    bind_prepared(root, clang, objects)


def bind_prepared(root, clang, objects):
    native = Path(__file__).resolve().parents[1]
    extra = root / 'build/native-ios-xd-extra'
    build_bindings(root, clang, fifo=True, matrix_abi=True, xd_rel=True, xd_menu=True, xd_player=True,
                   xd_text=True, xd_deck=True, target=WIN64_TARGET)
    directory = root / 'build/native-ios-xd-bindings'
    manifest = json.loads((directory / 'manifest.json').read_bytes())
    for unit, path in manifest['置換単位'].items():
        obj = (root / path).resolve()
        if unit not in objects or not obj.is_relative_to(directory) or sha(obj) != manifest['置換ハッシュ'][unit]:
            raise ValueError('Windows置換オブジェクトのハッシュが一致しません: ' + unit)
        objects[unit] = obj
    tool = compiler(root, clang)
    extra_registry = extra / 'registry.o'
    subprocess.run([*tool, '--no-default-config', '--target=' + WIN64_TARGET, '-O2', '-ffreestanding', '-nostdinc',
                    '-isystem', str(compiler_include(tool)), '-I' + str(native / 'core'), '-c',
                    extra / 'registry.c', '-o', extra_registry], check=True)
    all_objects = [*objects.values(), directory / 'bindings.o', directory / 'function_registry.o', extra_registry]
    for path in all_objects:
        require_coff(path)
    report = {'target': WIN64_TARGET, 'compiled_units': len(objects), 'disc_input': False,
              'game_objects': [{'path': path.relative_to(root).as_posix(), 'sha256': sha(path)} for path in all_objects]}
    output = root / 'reports/windows-xd-objects.json'
    output.write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    print(f'Windows XDのリンク入力を生成しました。{len(all_objects)} COFF: {output}', flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', required=True, type=Path, help='prepare_xd_static.pyで用意したリポジトリ外の作業先')
    parser.add_argument('--clang', help='Win64ターゲット対応のClang。例: zig clang')
    parser.add_argument('--linker', default='lld-link', help='未解決シンボルを診断するWindows COFFリンカー')
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--reuse-ir', action='store_true', help='同じWindows変換器による事前生成IRと追加データを再検査する')
    args = parser.parse_args()
    build(args.root, args.clang, command_words(args.linker), args.jobs, args.reuse_ir)

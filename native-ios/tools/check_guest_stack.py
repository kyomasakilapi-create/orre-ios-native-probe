"""専用スタックとbefix変換済み可変引数を、Apple ARM64の実コードで試験する。"""
import argparse
import json
import os
from pathlib import Path
import platform
import struct
import subprocess
import sys
from build_extra_probe import build_probe
from build_guest_probe import build


def check(root, port):
    root, port = Path(root).absolute(), Path(port).absolute()
    native = Path(__file__).resolve().parents[1]
    output = root / 'build/native-ios-guest-stack'
    output.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ); flags = []
    if sys.platform == 'win32':
        mingw = root / 'tools/windows/msys64/mingw64'
        clang = root / 'tools/windows/msys64/llvm-mingw/bin/clang-19.exe'
        compiler = mingw / 'bin/gcc.exe'
        env['PATH'] = str(mingw / 'bin') + os.pathsep + env.get('PATH', '')
        env['GCC_EXEC_PREFIX'] = mingw.as_posix() + '/lib/gcc/'
        env['COMPILER_PATH'] = str(mingw / 'bin')
        env['LIBRARY_PATH'] = str(mingw / 'lib') + os.pathsep + str(mingw / 'lib/gcc/x86_64-w64-mingw32/16.2.0')
        probe_target, host_target, suffix = 'arm64-apple-ios17.4.0', 'x86_64-w64-windows-gnu', '.exe'
    else:
        if platform.machine() != 'arm64': raise RuntimeError('実行試験にはApple ARM64のMacが必要です。Intel上の成功扱いはしません。')
        clang = compiler = subprocess.check_output(['xcrun', '--find', 'clang'], text=True).strip()
        sdk = subprocess.check_output(['xcrun', '--sdk', 'macosx', '--show-sdk-path'], text=True).strip()
        flags = ['-isysroot', sdk, '-mmacosx-version-min=11.0']
        probe_target = host_target = 'arm64-apple-macos11.0'; suffix = ''

    def run(command):
        r = subprocess.run(list(map(str, command)), env=env, capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=90)
        if r.returncode: raise RuntimeError(r.stdout + r.stderr + f'\n終了コード: {r.returncode}')
        return r.stdout

    obj, registry, pool = build_probe(clang, port, output / 'probe', probe_target, native,
                                     native / 'probes/variadic_probe.c', 'variadic_probe', allow_variadic=True,
                                     registry_name='orre_variadic_extra')
    assembly = output / 'bridge.o'
    run([clang, '--no-default-config', '--target=' + probe_target, '-c', native / 'core/guest_stack_arm64.S', '-o', assembly])
    assert struct.unpack_from('<II', obj.read_bytes()) == (0xfeedfacf, 0x100000c)
    build(clang, port, native / 'probes/guest_probe.c', output / 'basic.o', host_target)
    executable = output / ('run' + suffix)
    inputs = [native / 'core/guest_window.c', native / 'core/guest_stack.c', native / 'tests/guest_stack_runner.c', output / 'basic.o']
    if sys.platform != 'win32': inputs += [native / 'core/extra_image.c', registry, obj, assembly]
    run([compiler, *flags, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-DORRE_STACK_TEST_STANDALONE', '-I' + str(native / 'core'), *inputs, '-o', executable])
    result = run([executable]); print(platform.machine(), result.strip())
    report = {'CPU': platform.machine(), '結果': result.strip(), '実可変引数の実行': sys.platform != 'win32',
              '変換コード': str(obj), '追加データバイト数': len(pool.blob),
              '制限': '単一の同期スタックのみ。ゲームのOSスレッド・例外・longjmp・全体起動は未対応'}
    (output / 'result.json').write_text(json.dumps(report, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__); p.add_argument('--root', required=True); p.add_argument('--port', required=True)
    args = p.parse_args(); check(args.root, args.port)

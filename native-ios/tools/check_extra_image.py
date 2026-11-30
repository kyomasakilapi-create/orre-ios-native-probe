"""自作の32bit Cを変換し、追加データと初期化関数をWindows/Macの実コードで検証する。"""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
from extra_data import ExtraPool
from rewrite_ios_ir import rewrite
from build_guest_probe import build
from build_extra_probe import build_probe


def check(root, port):
    root, port = Path(root).absolute(), Path(port).absolute()
    native = Path(__file__).resolve().parents[1]
    output = root / 'build/native-ios-extra-runtime'
    output.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ)
    platform_flags = []
    if sys.platform == 'win32':
        mingw = root / 'tools/windows/msys64/mingw64'
        clang = root / 'tools/windows/msys64/llvm-mingw/bin/clang-19.exe'
        compiler = mingw / 'bin/gcc.exe'
        env['PATH'] = str(mingw / 'bin') + os.pathsep + env.get('PATH', '')
        env['GCC_EXEC_PREFIX'] = mingw.as_posix() + '/lib/gcc/'
        env['COMPILER_PATH'] = str(mingw / 'bin')
        env['LIBRARY_PATH'] = str(mingw / 'lib') + os.pathsep + str(mingw / 'lib/gcc/x86_64-w64-mingw32/16.2.0')
        target, suffix = 'x86_64-w64-windows-gnu', '.exe'
    else:
        clang = compiler = subprocess.check_output(['xcrun', '--find', 'clang'], text=True).strip()
        sdk = subprocess.check_output(['xcrun', '--sdk', 'macosx', '--show-sdk-path'], text=True).strip()
        platform_flags = ['-isysroot', sdk, '-mmacosx-version-min=11.0']
        target, suffix = os.uname().machine + '-apple-macos11.0', ''

    def run(command):
        result = subprocess.run(list(map(str, command)), env=env, capture_output=True, text=True, encoding='utf-8', errors='replace')
        if result.returncode: raise RuntimeError(result.stdout + result.stderr)
        return result.stdout

    obj, registry, pool = build_probe(clang, port, output, target, native)
    build(clang, port, native / 'probes/guest_probe.c', output / 'basic.o', target)
    executable = output / ('run' + suffix)
    run([compiler, *platform_flags, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-DORRE_EXTRA_TEST_STANDALONE', '-I' + str(native / 'core'),
         native / 'core/guest_window.c', native / 'core/extra_image.c', native / 'tests/extra_image_runner.c',
         registry, obj, output / 'basic.o', '-o', executable])
    result = run([executable]); print(result.strip())
    (output / 'result.json').write_text(json.dumps({'結果': result, '追加バイト数': len(pool.blob),
                                                  '再配置数': len(pool.relocations), '初期化数': len(pool.constructors),
                                                  '注意': '自作の検証コードのみ。全ゲームの初期化成功を意味しない'}, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', required=True)
    parser.add_argument('--port', required=True)
    args = parser.parse_args(); check(args.root, args.port)

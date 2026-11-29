"""合成ディスクの比較試験用に、C読み取り器と固定版Zstandardを共有ライブラリーへビルドする。"""
import argparse
import os
from pathlib import Path
import subprocess
import sys


def build(native, zstd, output, root=None):
    native, zstd, output = map(Path, (native, zstd, output))
    output.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ)
    platform_flags = []
    if sys.platform == 'win32':
        if root is None:
            raise RuntimeError('Windowsでは--rootで取得済み開発環境を指定してください')
        mingw = Path(root) / 'tools/windows/msys64/mingw64'
        compiler = str(mingw / 'bin/gcc.exe')
        env['PATH'] = str(mingw / 'bin') + os.pathsep + env.get('PATH', '')
        env['GCC_EXEC_PREFIX'] = mingw.as_posix() + '/lib/gcc/'
        env['COMPILER_PATH'] = str(mingw / 'bin')
        env['LIBRARY_PATH'] = str(mingw / 'lib') + os.pathsep + str(mingw / 'lib/gcc/x86_64-w64-mingw32/16.2.0')
        library = output / 'disc_reader.dll'
        linker = ['-shared', '-Wl,--export-all-symbols', '-lbcrypt']
    elif sys.platform == 'darwin':
        compiler = subprocess.check_output(['xcrun', '--find', 'clang'], text=True).strip()
        sdk = subprocess.check_output(['xcrun', '--sdk', 'macosx', '--show-sdk-path'], text=True).strip()
        platform_flags = ['-isysroot', sdk, '-mmacosx-version-min=11.0']
        library = output / 'libdisc_reader.dylib'
        linker = ['-dynamiclib']
    else:
        raise RuntimeError('現在はWindowsとMacが対象です')
    sources = sorted((zstd / 'lib/common').glob('*.c')) + sorted((zstd / 'lib/decompress').glob('*.c'))
    sources += [native / 'core/disc_reader.c']
    objects = []
    for index, source in enumerate(sources):
        obj = output / f'{index}-{source.stem}.o'
        flags = ['-Wall', '-Wextra', '-Werror'] if source == native / 'core/disc_reader.c' else []
        # CommonCryptoのSHA-1はRVZ形式に指定された既存ハッシュの照合専用。
        command = [compiler, *platform_flags, '-std=c11', '-O2', '-fPIC', '-DZSTD_DISABLE_ASM', '-DZSTD_LEGACY_SUPPORT=0',
                   '-Wno-deprecated-declarations', *flags, '-I' + str(zstd / 'lib'),
                   '-I' + str(native / 'core'), '-c', str(source), '-o', str(obj)]
        result = subprocess.run(command, env=env, capture_output=True, text=True, encoding='utf-8', errors='replace')
        if result.returncode:
            raise RuntimeError(result.stdout + result.stderr)
        objects.append(str(obj))
    result = subprocess.run([compiler, *platform_flags, *objects, *linker, '-o', str(library)], env=env,
                            capture_output=True, text=True, encoding='utf-8', errors='replace')
    if result.returncode:
        raise RuntimeError(result.stdout + result.stderr)
    return library


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--native', required=True)
    parser.add_argument('--zstd', required=True)
    parser.add_argument('--output', required=True)
    parser.add_argument('--root')
    args = parser.parse_args()
    print(build(args.native, args.zstd, args.output, args.root))

"""自作C/LLVM試験のローカル実行環境。認証情報や実ゲームは使用しない。"""
import os
from pathlib import Path
import subprocess
import sys


def native_tools():
    env = dict(os.environ)
    if sys.platform == 'win32':
        root = Path(__file__).resolve().parents[2]
        if Path('O:/').exists() and Path('O:/').resolve() == root: root = Path('O:/')
        mingw = root / 'tools/windows/msys64/mingw64'
        env['PATH'] = str(mingw / 'bin') + os.pathsep + env.get('PATH', '')
        env['GCC_EXEC_PREFIX'] = mingw.as_posix() + '/lib/gcc/'
        env['COMPILER_PATH'] = str(mingw / 'bin')
        env['LIBRARY_PATH'] = str(mingw / 'lib') + os.pathsep + str(mingw / 'lib/gcc/x86_64-w64-mingw32/16.2.0')
        return root / 'tools/windows/msys64/llvm-mingw/bin/clang-19.exe', mingw / 'bin/gcc.exe', ['--target=x86_64-w64-windows-gnu'], [], env, '.exe'
    if sys.platform.startswith('linux'):
        return env.get('COLO_TEST_CLANG', 'clang'), 'cc', [], [], env, ''
    clang = subprocess.check_output(['xcrun', '--find', 'clang'], text=True).strip()
    sdk = subprocess.check_output(['xcrun', '--sdk', 'macosx', '--show-sdk-path'], text=True).strip()
    flags = ['-isysroot', sdk, '-mmacosx-version-min=11.0']
    return clang, clang, flags, flags, env, ''

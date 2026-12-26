"""合成ISOでGC6E01のDVD・REL・GX SDKセッションの所有と解除を検証する。"""
import argparse
import os
from pathlib import Path
import platform
import re
import subprocess
import sys
import tempfile

NATIVE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(NATIVE / 'tests'))
from native_test_support import native_tools


def check(library):
    _, cc, _, flags, env, extension = native_tools()
    core = NATIVE / 'core'
    renderer = NATIVE / 'renderer-check'
    library = library.resolve(strict=True)
    if sys.platform == 'win32':
        env['PATH'] = str(library.parent) + os.pathsep + env['PATH']
    sources = [
        'colosseum_boot_abi', 'colosseum_rel_layout', 'colosseum_rel_fingerprint',
        'colosseum_rel_stage', 'colosseum_rel_runtime', 'colosseum_rel_entry', 'dvd_services',
        'function_dispatch', 'runtime_core', 'extra_image', 'guest_window', 'guest_access', 'xd_console_control',
        'os_context', 'video', 'colosseum_exception', 'colosseum_heap_check', 'guest_stack', 'os_threads', 'xd_pad',
    ]
    with tempfile.TemporaryDirectory(prefix='orre-colosseum-session-') as directory:
        output = Path(directory)
        executable = output / ('check' + extension)
        dynamic_loader = ['-ldl'] if sys.platform.startswith('linux') else []
        objects = []
        if sys.platform == 'darwin' and platform.machine() == 'arm64':
            sources += ['thread_stack', 'native_thread']
            stack = output / 'guest_stack_arm64.o'
            subprocess.run([cc, *flags, '-c', core / 'guest_stack_arm64.S', '-o', stack], env=env, check=True)
            objects.append(stack)
        subprocess.run([cc, *flags, '-std=c11', '-Wall', '-Wextra', '-Werror', '-DORRE_RUNTIME_BUILD', '-DORRE_GC6E01_COMPLETIONS',
                        '-I', core, '-I', renderer, NATIVE / 'tests/colosseum_boot_session_test.c',
                        *(core / (name + '.c') for name in sources), *objects, library, *dynamic_loader,
                        '-pthread', '-o', executable],
                       env=env, check=True)
        subprocess.run([executable], env=env, check=True, timeout=30)
        for flag, address in (('--missing-indirect', '81c00040'), ('--missing-state-handler', '80003110'),
                              ('--missing-heap-allocator', '80003114')):
            reported = subprocess.run([executable, flag], env=env, capture_output=True,
                                      encoding='utf-8', timeout=30)
            message = re.fullmatch(rf'GC6E01 関数表が間接呼出しを拒否しました。要求={address} 呼出し元=\+0x([0-9a-f]+)\n',
                                   reported.stderr)
            if reported.returncode != 73 or not message:
                raise RuntimeError(f'GC6E01の間接呼出しの診断が一致しません。\n{reported.stderr}')
            if (sys.platform == 'darwin' or sys.platform.startswith('linux')) and not int(message[1], 16):
                raise RuntimeError('GC6E01の間接呼出し元の相対位置を取得できません。')
        quiet = subprocess.run([executable, '--missing-indirect-quiet'], env=env, capture_output=True, timeout=30)
        if quiet.returncode != 73 or quiet.stderr:
            raise RuntimeError('診断モード無効時のGC6E01の間接呼出しが一致しません。')
        print('GC6E01 メニュー表：合成レコードからの呼出しと、未登録番地を選んだときの起動診断を確認しました。')
        print('GC6E01 HSD状態表：ビッグエンディアンのマスク選択、登録済み関数の実行と、対象の未登録番地の拒否を確認しました。')
        print('GC6E01 HSDメモリー：5欄の呼出し、未登録の確保関数の拒否、SDKの残容量と破損ヒープの拒否を確認しました。')
        wrong_handler = subprocess.run([executable, '--wrong-error-handler'], env=env, capture_output=True,
                                       encoding='utf-8', timeout=30)
        if wrong_handler.returncode != 73 or wrong_handler.stderr:
            raise RuntimeError('GC6E01が異なる型の例外コールバックを拒否できません。')
        missing_retrace = subprocess.run([executable, '--missing-pre-retrace'], env=env, capture_output=True, timeout=30)
        if missing_retrace.returncode != 73 or missing_retrace.stderr:
            raise RuntimeError('GC6E01の未登録のVIコールバックを登録したときのSIGABRTを再現できません。')
        print('GC6E01 VI：未登録でSIGABRTを確認し、登録時は再走査前後のコールバックを確認しました。')



if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--library', type=Path, required=True)
    check(parser.parse_args().library)

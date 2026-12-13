"""GC6E01の診断用バックチェーンと固定版呼び出しを合成入力で検証する。"""
from pathlib import Path
import platform
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from colosseum_sdk_providers import verify_stack_pointer_calls
from native_test_support import native_tools


class ColosseumStackTraceTests(unittest.TestCase):
    def test_only_pinned_stack_walk_calls_this_api(self):
        source = '''define void @fn_800060F0() {
  %sp = call i32 @OSGetStackPointer() #1
  ret void
}
declare dso_local i32 @OSGetStackPointer() #1
'''
        verify_stack_pointer_calls('game_main_tail', source)
        for unit, text in (('other', source), ('game_main_tail', source.replace('i32', 'ptr')),
                           ('game_main_tail', source.replace('fn_800060F0', 'unexpected')),
                           ('game_main_tail', source.replace('  %sp = call i32 @OSGetStackPointer() #1\n', ''))):
            with self.subTest(unit=unit, text=text), self.assertRaisesRegex(ValueError, 'スタック診断'):
                verify_stack_pointer_calls(unit, text)

    def test_checked_frames_are_copied_as_big_endian_records(self):
        tests = Path(__file__).resolve().parent
        core = tests.parent / 'core'
        _, cc, _, flags, env, extension = native_tools()
        sources = [core / (name + '.c') for name in ('guest_window', 'guest_access', 'thread_stack', 'runtime_core')]
        if sys.platform == 'darwin' and platform.machine() == 'arm64':
            sources += [core / 'guest_stack.c', core / 'guest_stack_arm64.S', core / 'native_thread.c']
            flags = [*flags, '-fno-omit-frame-pointer', '-mno-omit-leaf-frame-pointer']
        with tempfile.TemporaryDirectory() as directory:
            executable = Path(directory) / ('colosseum-stack-trace-test' + extension)
            subprocess.run([cc, *flags, '-std=c11', '-Wall', '-Wextra', '-Werror', '-DORRE_RUNTIME_BUILD', '-I', core,
                            tests / 'colosseum_stack_trace_test.c', *sources, '-o', executable], env=env, check=True)
            subprocess.run([executable], env=env, check=True)

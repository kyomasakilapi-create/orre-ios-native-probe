"""GC6E01のDecrementer例外登録と型、MEM1、実行寿命を合成入力で検証する。"""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


NATIVE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(NATIVE / 'tools'))
from colosseum_error_abi import (CALLBACK, DECREMENTER_ADDRESS, DECREMENTER_HANDLER, DECREMENTER_RETURN, UNIT,
                                 normalize_decrementer_return, verify_decrementer_handler)
from native_test_support import native_tools


REGISTRATION = f'''define void @{CALLBACK}(i32 %error, ptr %context, ...) {{
  %base = load i64, ptr @orre_guest_base, align 8
  %address = add i64 %base, {DECREMENTER_ADDRESS}
  %handler = inttoptr i64 %address to ptr
  call void @__OSSetExceptionHandler(i32 noundef 8, ptr noundef %handler) #1
  ret void
}}
declare void @__OSSetExceptionHandler(i32 noundef, ptr noundef) #1
define void @{DECREMENTER_HANDLER}(i32 %exception, ptr %context) {{
  call void @OSLoadContext(ptr noundef %context) #1
  ret void
}}
declare void @OSLoadContext(ptr)
'''


class ColosseumExceptionTests(unittest.TestCase):
    def test_fixed_registration_and_handler_abi(self):
        verify_decrementer_handler(UNIT, REGISTRATION)
        self.assertEqual(normalize_decrementer_return(UNIT, REGISTRATION).count('@' + DECREMENTER_RETURN), 2)
        with self.assertRaisesRegex(ValueError, '末尾'):
            normalize_decrementer_return(UNIT, REGISTRATION.replace('#1\n  ret void\n}\ndeclare void @OSLoadContext',
                                                                      '#1\n  call void @other()\n  ret void\n}\ndeclare void @OSLoadContext'))
        invalid = (
            ('unexpected_unit', REGISTRATION),
            (UNIT, REGISTRATION.replace(CALLBACK, 'another_callback')),
            (UNIT, REGISTRATION.replace('noundef 8', 'noundef 7')),
            (UNIT, REGISTRATION.replace(str(DECREMENTER_ADDRESS), str(DECREMENTER_ADDRESS + 4))),
            (UNIT, REGISTRATION.replace('i32 %exception, ptr %context', 'i8 %exception, ptr %context')),
            (UNIT, REGISTRATION.replace('ptr noundef %handler', 'ptr noundef %forged')),
        )
        for unit, fixture in invalid:
            with self.subTest(unit=unit, fixture=fixture), self.assertRaisesRegex(ValueError, 'Decrementer例外'):
                verify_decrementer_handler(unit, fixture)

    def test_registration_and_guest_context(self):
        core = NATIVE / 'core'
        _, cc, _, flags, env, extension = native_tools()
        modules = ('colosseum_exception', 'runtime_core', 'function_dispatch', 'extra_image', 'guest_window', 'guest_access',
                   'os_context')
        with tempfile.TemporaryDirectory() as directory:
            executable = Path(directory) / ('colosseum-exception' + extension)
            subprocess.run([cc, *flags, '-std=c11', '-DORRE_RUNTIME_BUILD', '-Wall', '-Wextra', '-Werror',
                            '-I', core, NATIVE / 'tests/colosseum_exception_test.c',
                            *(core / (module + '.c') for module in modules), '-o', executable], env=env, check=True)
            subprocess.run([executable], env=env, check=True, timeout=10)
            for reason in ('exception', 'type', 'pointer', 'owner', 'clear-owner', 'return-other-context'):
                with self.subTest(reason=reason):
                    rejected = subprocess.run([executable, f'--reject-{reason}'], env=env, timeout=10)
                    self.assertEqual(rejected.returncode, 73)

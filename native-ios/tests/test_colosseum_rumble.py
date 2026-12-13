"""固定版GC6E01のコマンドの形と、共有振動実装までの接続を合成データで検査する。"""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from colosseum_input_abi import MOTOR_UNIT, normalize_motor_abi
from native_test_support import native_tools


IR = '''declare dso_local void @fn_800AB4FC(ptr noundef) #1
define void @GSinputInit(ptr %commands) {
  call void @fn_800AB4FC(ptr noundef %commands) #1
  ret void
}
define void @inputUpdateMotors(ptr %commands) {
  call void @fn_800AB4FC(ptr noundef %commands) #1
  ret void
}
attributes #1 = { nounwind }
'''


class ColosseumRumbleTests(unittest.TestCase):
    def test_rejects_changed_declarations_and_callers(self):
        for unit, source in (
            ('other_unit', IR),
            (MOTOR_UNIT, IR.replace('@GSinputInit', '@other_call')),
            (MOTOR_UNIT, IR.replace('ptr noundef %commands', 'i32 noundef 0')),
            (MOTOR_UNIT, IR + '@callback = global ptr @fn_800AB4FC\n'),
        ):
            with self.subTest(unit=unit), self.assertRaisesRegex(ValueError, '振動コマンド'):
                normalize_motor_abi(unit, source)

    def test_compiled_calls_deliver_big_endian_motor_commands(self):
        tests = Path(__file__).resolve().parent
        core = tests.parent / 'core'
        clang, cc, clang_flags, flags, env, extension = native_tools()
        updated = normalize_motor_abi(MOTOR_UNIT, IR)
        self.assertEqual(updated, IR.replace('@fn_800AB4FC', '@PADControlAllMotors'))
        with tempfile.TemporaryDirectory() as directory:
            work = Path(directory)
            ir, obj = work / 'rumble.ll', work / 'rumble.o'
            executable = work / ('colosseum-rumble-test' + extension)
            ir.write_text(updated, encoding='utf-8')
            subprocess.run([str(clang), *clang_flags, '-Wno-override-module', '-c', str(ir), '-o', str(obj)],
                           check=True, env=env)
            sources = ['xd_pad', 'runtime_core', 'guest_window', 'guest_access', 'function_dispatch', 'extra_image']
            subprocess.run([str(cc), *flags, '-std=c11', '-Wall', '-Wextra', '-Werror', '-DORRE_RUNTIME_BUILD',
                            '-I', str(core), str(tests / 'colosseum_rumble_test.c'), str(obj),
                            *(str(core / (name + '.c')) for name in sources), '-o', str(executable)], check=True, env=env)
            subprocess.run([str(executable)], check=True, env=env)

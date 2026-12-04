"""固定版起動のMI保護呼び出しと、ディスク不要のランタイムを検証する。"""
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import unittest


NATIVE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(NATIVE / 'tools'))
from colosseum_sdk_providers import verify_memory_protection_calls
from native_test_support import native_tools


BOOT_IR = '''define dso_local void @fn_80006250() #0 {
entry:
  call void @OSProtectRange(i32 noundef 0, i32 noundef 0, i32 noundef -2147483648, i32 noundef 3) #5
  call void @OSProtectRange(i32 noundef 1, i32 noundef -2122317824, i32 noundef 25165824, i32 noundef 3) #5
  ret void
}
declare dso_local void @OSProtectRange(i32 noundef, i32 noundef, i32 noundef, i32 noundef) #1
'''


class MemoryProtection(unittest.TestCase):
    def test_fixed_calls(self):
        verify_memory_protection_calls('game_main_tail', BOOT_IR)
        cases = (
            ('game_main', BOOT_IR),
            ('game_main_tail', BOOT_IR.replace('fn_80006250', 'another_caller')),
            ('game_main_tail', BOOT_IR.replace('i32 noundef 3) #5', 'i32 noundef 2) #5', 1)),
            ('game_main_tail', BOOT_IR.replace('i32 noundef -2122317824', 'i32 noundef %address')),
            ('game_main_tail', BOOT_IR.replace('  ret void\n', BOOT_IR.splitlines()[2] + '\n  ret void\n')),
        )
        for unit, ir in cases:
            with self.subTest(unit=unit, ir=ir), self.assertRaises(ValueError):
                verify_memory_protection_calls(unit, ir)

    def test_runtime_state(self):
        core = NATIVE / 'core'
        _, compiler, _, flags, env, extension = native_tools()
        with TemporaryDirectory() as directory:
            binary = Path(directory) / ('colosseum_memory_protection_test' + extension)
            sources = ['colosseum_memory_protection.c', 'guest_window.c', 'guest_access.c', 'runtime_core.c']
            subprocess.run([str(compiler), *flags, '-std=c11', '-DORRE_RUNTIME_BUILD', '-Wall', '-Wextra', '-Werror',
                            '-I' + str(core), *(core / name for name in sources),
                            NATIVE / 'tests/colosseum_memory_protection_test.c', '-o', binary], check=True, env=env)
            subprocess.run([binary], check=True, env=env)


if __name__ == '__main__':
    unittest.main()

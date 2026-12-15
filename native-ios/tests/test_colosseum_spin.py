"""素材を使わずGC6E01の待機中の完了通知と整数変換を検査する。"""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory
import unittest

from native_test_support import native_tools


class ColosseumSpinTests(unittest.TestCase):
    def test_masked_completion_and_unsigned_conversion(self):
        native = Path(__file__).resolve().parents[1]
        core = native / 'core'
        _, compiler, _, flags, env, extension = native_tools()
        with TemporaryDirectory() as directory:
            binary = Path(directory) / ('colosseum_spin' + extension)
            sources = ('guest_window.c', 'guest_access.c', 'runtime_core.c', 'colosseum_g1_hooks.c')
            subprocess.run([str(compiler), *flags, '-std=c11', '-DORRE_RUNTIME_BUILD', '-Wall', '-Wextra', '-Werror',
                            '-I', str(core), *(core / source for source in sources),
                            native / 'tests/colosseum_spin_runner.c', '-o', binary], env=env, check=True)
            subprocess.run([binary], env=env, check=True)

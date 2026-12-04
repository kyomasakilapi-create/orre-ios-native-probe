import os
from pathlib import Path
import subprocess
import tempfile
import unittest

from native_test_support import native_tools


class ColosseumDrawDoneTests(unittest.TestCase):
    def test_fifo_completion_dispatch_and_teardown(self):
        native = Path(__file__).resolve().parents[1]
        _, cc, _, flags, env, suffix = native_tools()
        cxx = env.get('CXX', os.fspath(cc).replace('gcc', 'g++').replace('clang', 'clang++'))
        if cxx == 'cc':
            cxx = 'c++'
        core, renderer = native / 'core', native / 'renderer-check'
        common = [*flags, '-Wall', '-Wextra', '-Werror', '-DORRE_RUNTIME_BUILD=1',
                  '-I', str(core), '-I', str(renderer)]
        with tempfile.TemporaryDirectory() as temp:
            output = Path(temp)
            objects = []
            for name in ('guest_window', 'guest_access', 'extra_image', 'function_dispatch',
                         'runtime_core', 'os_context'):
                obj = output / (name + '.o')
                subprocess.run([cc, *common, '-c', core / (name + '.c'), '-o', obj], check=True, env=env)
                objects.append(obj)
            fixture = output / ('draw-done' + suffix)
            subprocess.run([cxx, *common, '-std=c++17', renderer / 'colosseum_draw_done.cpp',
                            native / 'tests' / 'colosseum_draw_done_runner.cpp', *objects, '-o', fixture],
                           check=True, env=env)
            subprocess.run([fixture], check=True, env=env, timeout=10)

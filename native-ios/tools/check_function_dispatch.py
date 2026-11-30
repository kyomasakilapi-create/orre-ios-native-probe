"""ゲームの代わりに自作関数で、静的関数表を実行確認する。"""
from pathlib import Path
import subprocess
import sys
import tempfile
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tests'))
from native_test_support import native_tools


def check():
    native = Path(__file__).resolve().parents[1]
    _, cc, _, flags, env, suffix = native_tools()
    with tempfile.TemporaryDirectory(prefix='orre-dispatch-') as directory:
        executable = Path(directory) / ('check' + suffix)
        command = [cc, *flags, '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-I' + str(native / 'core'),
                   native / 'core/function_dispatch.c', native / 'core/extra_image.c', native / 'tests/function_dispatch_runner.c', '-o', executable]
        for command in [command, [executable]]:
            result = subprocess.run(list(map(str, command)), env=env, capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=60)
            if result.returncode: raise RuntimeError(result.stdout + result.stderr)
            if result.stdout: print(result.stdout.strip())


if __name__ == '__main__': check()

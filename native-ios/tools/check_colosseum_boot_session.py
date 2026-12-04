"""合成ISOでGC6E01のDVD・REL・GX SDKセッションの所有と解除を検証する。"""
import argparse
import os
from pathlib import Path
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
        'function_dispatch', 'runtime_core', 'extra_image', 'guest_window', 'guest_access',
    ]
    with tempfile.TemporaryDirectory(prefix='orre-colosseum-session-') as directory:
        executable = Path(directory) / ('check' + extension)
        subprocess.run([cc, *flags, '-std=c11', '-Wall', '-Wextra', '-Werror', '-DORRE_RUNTIME_BUILD',
                        '-I', core, '-I', renderer, NATIVE / 'tests/colosseum_boot_session_test.c',
                        *(core / (name + '.c') for name in sources), library, '-o', executable],
                       env=env, check=True)
        subprocess.run([executable], env=env, check=True, timeout=30)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--library', type=Path, required=True)
    check(parser.parse_args().library)

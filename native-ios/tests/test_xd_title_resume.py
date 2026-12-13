"""固定版のタイトル遷移を、ディスクを使わずに検査する。"""
import argparse
from pathlib import Path
import re
import subprocess
import sys
import tempfile

NATIVE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(NATIVE / 'tools'))
from xd_field_save_source import adapt_field_card


def function(source, name):
    definition = re.search(rf'^.*\b{name}\([^\n]*\) \{{\n', source, re.M)
    if definition is None:
        raise ValueError(f'固定版に関数定義がありません: {name}')
    return source[definition.start():source.index('\n}', definition.end()) + 2]


def main(port):
    source = adapt_field_card((port / 'build/xd-game/mirror/src/game/menuTitle.cpp').read_text())
    with tempfile.TemporaryDirectory(prefix='orre-resume-test-') as location:
        folder = Path(location)
        names = ('_menuTitleNormalButton', 'menuTitleButton', '_selectMenu', 'menuTitle')
        (folder / 'title.inc').write_text('\n\n'.join(function(source, name) for name in names))
        core = NATIVE / 'core'
        subprocess.run(['cc', '-std=c11', '-DORRE_RUNTIME_BUILD', '-I', core, '-c',
                        core / 'xd_field_save.c', '-o', folder / 'save.o'], check=True)
        subprocess.run(['c++', '-std=c++17', '-I', core, '-I', folder,
                        NATIVE / 'tests/xd_title_resume_runner.cpp', folder / 'save.o',
                        '-o', folder / 'resume'], check=True)
        subprocess.run([folder / 'resume'], check=True, timeout=10)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', type=Path, required=True)
    main(parser.parse_args().port)

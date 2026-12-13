"""固定版のタイトル遷移を、ディスクを使わずに検査する。"""
import argparse
from pathlib import Path
import re
import subprocess
import sys
import tempfile

NATIVE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(NATIVE / 'tools'))
from xd_field_save_source import adapt_field_card_ack, adapt_field_buttons, adapt_field_card, adapt_field_logo, adapt_field_title


def function(source, name):
    definition = re.search(rf'^[A-Za-z_][^;\n]*\b{name}\([^\n]*\)[ \n]\{{\n', source, re.M)
    if definition is None:
        raise ValueError(f'固定版に関数定義がありません: {name}')
    return source[definition.start():source.index('\n}', definition.end()) + 2]


def main(port):
    game = port / 'build/xd-game/mirror/src/game'
    title = adapt_field_card((game / 'menuTitle.cpp').read_text(encoding='utf-8'))
    logo = adapt_field_logo((game / 'menuLogoDemo.cpp').read_text(encoding='utf-8'))
    menu = adapt_field_buttons((game / 'pxdvs/app/menu/menu.cpp').read_text(encoding='utf-8'))
    message = adapt_field_card_ack((game / 'pxdvs/GSAPI/GSmsg/GSmsg.cpp').read_text(encoding='utf-8'))
    top = adapt_field_title((game / 'menuTop.cpp').read_text(encoding='utf-8'))
    with tempfile.TemporaryDirectory(prefix='orre-resume-test-') as location:
        folder = Path(location)
        names = ('_menuTitleNormalButton', 'menuTitleButton', '_selectMenu', 'menuTitle')
        parts = [function(title, name) for name in names]
        parts += [function(logo, name) for name in ('_menuNintendoWarningButtonNormal', 'menuNintendoWarningButton')]
        parts += [function(menu, 'menuButtonNormal'), function(top, '_menuTopLoadCheck'), function(message, 'GSmsgMain')]
        (folder / 'title.inc').write_text('\n\n'.join(parts), encoding='utf-8')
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

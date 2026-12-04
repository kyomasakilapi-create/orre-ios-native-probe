"""固定版のカード接続を、原作データとディスクなしで別プロセスまで検査する。"""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

NATIVE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(NATIVE / 'tools'))
from xd_card import CARD_RENAMES, CARD_REPLACEMENTS


def run_checks(port, compiler):
    card_source = port.resolve() / 'host' / 'card.c'
    if not card_source.is_file():
        raise ValueError('固定版カードのソースがありません')
    core = NATIVE / 'core'
    with tempfile.TemporaryDirectory(prefix='orre-card-test-') as temporary:
        folder = Path(temporary)
        provider = folder / 'card_provider.c'
        replaced = sorted(CARD_REPLACEMENTS)
        # 本番のLLVM処理が非公開にする旧実装を、Cコンパイラーの関数名でも分離する。
        provider.write_text(''.join(f'#define {name} old_{name}\n' for name in replaced)
                            + f'#include {json.dumps(str(card_source))}\n'
                            + ''.join(f'#undef {name}\n' for name in replaced)
                            + f'#include {json.dumps(str(core / "xd_card_mutations.c"))}\n', encoding='utf-8')
        rules = folder / 'card_provider.o'
        subprocess.run([compiler, '-std=gnu11', '-O2', '-DCOLO_XD=1', '-I', str(card_source.parent),
                        '-include', core / 'xd_card_memory.h',
                        *(f'-D{target}={replacement}' for target, replacement in CARD_RENAMES.items()),
                        '-c', provider, '-o', rules], check=True, timeout=30)
        sources = ('xd_card_bridge.c', 'guest_window.c', 'guest_access.c', 'runtime_core.c',
                   'function_dispatch.c', 'extra_image.c')
        runner = folder / 'card-lifecycle'
        subprocess.run([compiler, '-std=gnu11', '-O2', '-DORRE_RUNTIME_BUILD', '-I', core,
                        NATIVE / 'tests' / 'xd_card_lifecycle_runner.c', *(core / name for name in sources),
                        rules, '-o', runner], check=True, timeout=30)

        first = folder / 'first'
        alternate = folder / 'alternate'
        temporary_save = first / 'colo-port' / 'xd' / 'card-a' / 'SyntheticSave.dat.new'
        env = os.environ.copy()
        env.pop('COLO_NOCARD', None)
        env['XDG_DATA_HOME'] = str(first)
        subprocess.run([runner, 'write', temporary_save, alternate], env=env, check=True, timeout=20)
        # 中断から回収された未確定の一時ファイルを、新しいプロセスが読まないことも確認する。
        temporary_save.write_bytes(b'Incomplete synthetic replacement')
        subprocess.run([runner, 'read'], env=env, check=True, timeout=20)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--port', type=Path, required=True, help='復元済み固定版のルート')
    parser.add_argument('--cc', default='cc')
    options = parser.parse_args()
    run_checks(options.port, options.cc)

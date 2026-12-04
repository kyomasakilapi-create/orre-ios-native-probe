"""固定版の公開ソースから、ディスク不要のGC6E01静的検査入力を作る。"""
import argparse
import json
import os
from pathlib import Path
import re
import sys

from cloud_bootstrap import LOCK, command, restore_repo
from prepare_xd_static import REPO, checkout, run


def prepare(root, cache, fetch=False):
    root, cache = root.resolve(), cache.resolve()
    if any(left.is_relative_to(right) or right.is_relative_to(left)
           for left, right in ((root, REPO), (cache, REPO), (root, cache))):
        raise ValueError('公開リポジトリの外に、互いに独立した作業先と取得キャッシュを指定してください')

    locks = json.loads(LOCK.read_text(encoding='utf-8'))
    pinned = {row['path']: row for row in locks['repositories']}
    port = root / 'build/native-port-colosseum-pin'
    decomp = root / 'build/decomp'
    sources = [('repos/pokemon-colosseum', port), ('repos/pkmn-colosseum', decomp)]
    for name, _ in sources:
        row = pinned[name]
        source = cache / name
        if fetch and not source.exists():
            restore_repo(row, cache)
        if command(['git', 'rev-parse', 'HEAD', 'HEAD^{tree}'], source).splitlines() != [row['commit'], row['tree']]:
            raise ValueError(f'取得済みの固定コミットとツリーが一致しません: {name}')

    root.mkdir(parents=True)
    (root / 'reports').mkdir()
    (root / 'build').mkdir()
    for name, destination in sources:
        checkout(cache / name, destination, pinned[name]['commit'])

    # Gitの追跡ファイルだけを新しい作業先に取り出し、上流のROM不要のメタデータ経路を使う。
    media = decomp / 'orig'
    if any(path.is_file() and path != media / 'GC6E01/.gitkeep' for path in media.rglob('*')):
        raise ValueError('ディスク不要の検査に原本のファイルを使用できません')
    run(sys.executable, 'configure.py', cwd=decomp)
    build = port / 'build'
    build.mkdir()
    env = {**os.environ, 'COLO_GAME': 'colosseum', 'COLO_PORT': str(port), 'DECOMP': str(decomp)}
    for tool, args in (
        ('colo-tools/manifest', (decomp, port / 'manifest.json')),
        ('symbols', (decomp / 'config/GC6E01', build / 'syms_main.json')),
        ('rels', ()),
        ('units', ()),
        ('decomp_patch', ('apply',)),
        ('gen_build', ()),
    ):
        run(sys.executable, '-I', port / 'tools' / f'{tool}.py', *args, env=env)

    ninja = (build / 'build.ninja').read_text(encoding='utf-8')
    units = re.findall(r'^  unit = (\S+)$', ninja, re.M)
    modules = sorted(path.stem.removeprefix('syms_rel_') for path in build.glob('syms_rel_*.json'))
    if len(units) != 1633 or len(set(units)) != len(units) or len(modules) != 25:
        raise ValueError('固定版GC6E01の1633単位または25 RELと一致しません')
    main_symbols = json.loads((build / 'syms_main.json').read_text(encoding='utf-8'))
    summary = {
        'disc_id': 'GC6E01',
        'revision': 0,
        'stage': 'diskless_static_plan',
        'sources': {name: pinned[name]['commit'] for name, _ in sources},
        'units': len(units),
        'rel_units': sum(unit.startswith('rel_') for unit in units),
        'port_units': sum(unit.startswith('port_') for unit in units),
        'rel_modules': modules,
        'dol_entry': main_symbols['funcs']['__start'],
        'game_main': main_symbols['funcs']['main'],
        'dol_data_symbols': len(main_symbols['data']),
        'dol_function_symbols': len(main_symbols['funcs']),
    }
    (root / 'reports/colosseum-static-plan.json').write_text(json.dumps(summary, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', required=True, type=Path)
    parser.add_argument('--cache', required=True, type=Path)
    parser.add_argument('--fetch', action='store_true', help='不足している固定版の公開ソースだけ取得する')
    args = parser.parse_args()
    prepare(args.root, args.cache, args.fetch)

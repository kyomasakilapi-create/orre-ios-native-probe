"""固定版の取得済みGitから、ディスク素材不要のXD静的検査入力を作る。"""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys


REPO = Path(__file__).resolve().parents[1]


def run(*argv, **kwargs):
    subprocess.run(argv, check=True, **kwargs)


def checkout(source, destination, commit):
    head = subprocess.check_output(('git', '-C', source, 'rev-parse', 'HEAD'), text=True).strip()
    if head != commit:
        raise ValueError(f'取得済みの固定版が一致しません: {source}')
    run('git', 'clone', '--quiet', '--no-hardlinks', '--no-checkout', source, destination)
    run('git', '-C', destination, '-c', 'core.autocrlf=false', 'checkout', '--quiet', '--detach', commit)


def prepare(root, cache):
    root, cache = root.resolve(), cache.resolve()
    if root.is_relative_to(REPO) or root.is_relative_to(cache) or cache.is_relative_to(root):
        raise ValueError('公開リポジトリと取得キャッシュの外に作業先を指定してください')
    locks = json.loads((REPO / 'cloud/dependencies.lock.json').read_text(encoding='utf-8'))
    commits = {row['path']: row['commit'] for row in locks['repositories']}
    root.mkdir(parents=True)
    (root / 'reports').mkdir()
    (root / 'build').mkdir()
    port = root / 'build/native-port-xd-pin'
    decomp = root / 'build/decomp'
    for name, destination in (('repos/pokemon-colosseum', port), ('repos/Pokemon-XD-Decomp', decomp)):
        checkout(cache / name, destination, commits[name])
    run(sys.executable, 'configure.py', cwd=decomp)
    build = port / 'build/xd-game'
    build.mkdir(parents=True)
    env = {**os.environ, 'COLO_GAME': 'xd', 'COLO_PORT': str(port), 'DECOMP': str(decomp)}
    for tool, args in (
        ('symbols', (decomp / 'config/GXXE01', build / 'syms_main.json', '--cxx')),
        ('units', ()),
        ('decomp_patch', ('apply',)),
        ('gen_build', ()),
    ):
        run(sys.executable, '-I', port / 'tools' / f'{tool}.py', *args, env=env)
    plan = (build / 'build.ninja').read_text(encoding='utf-8')
    if sum(line.startswith('  unit = ') for line in plan.splitlines()) != 552:
        raise ValueError('固定版の552単位と一致しません')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', required=True, type=Path)
    parser.add_argument('--cache', required=True, type=Path)
    args = parser.parse_args()
    prepare(args.root, args.cache)

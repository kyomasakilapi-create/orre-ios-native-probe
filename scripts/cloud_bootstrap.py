"""固定版の公開依存を作業領域へ復元する。ROM・認証情報を使用しない。"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
LOCK = ROOT / 'cloud/dependencies.lock.json'


def command(args, cwd=None):
    result = subprocess.run(args, cwd=cwd, env={**os.environ, 'GIT_TERMINAL_PROMPT': '0'},
                            capture_output=True, text=True, timeout=600)
    if result.returncode:
        raise RuntimeError('処理失敗: ' + ' '.join(map(str, args)) + '\n' + result.stderr[-3000:])
    return result.stdout.strip()


def restore_repo(row, cache):
    target = cache / row['path']
    if target.exists():
        if command(['git', 'status', '--porcelain'], target):
            raise RuntimeError('変更のある依存を上書きしません: ' + row['path'])
        if command(['git', 'remote', 'get-url', 'origin'], target) != row['url']:
            raise RuntimeError('依存の取得元が一致しません: ' + row['path'])
    else:
        target.mkdir(parents=True)
        command(['git', 'init'], target)
        command(['git', 'remote', 'add', 'origin', row['url']], target)
    command(['git', '-c', 'core.autocrlf=false', 'fetch', '--depth=1', 'origin', row['commit']], target)
    command(['git', '-c', 'core.autocrlf=false', 'checkout', '--detach', row['commit']], target)
    head = command(['git', 'rev-parse', 'HEAD'], target)
    tree = command(['git', 'rev-parse', 'HEAD^{tree}'], target)
    if head != row['commit'] or tree != row['tree']:
        raise RuntimeError('指定版と一致しません: ' + row['path'])
    command(['git', 'fsck', '--full', '--no-dangling'], target)
    print('固定版とGit整合性一致: ' + row['path'], flush=True)
    return {'path': row['path'], 'commit': head, 'tree': tree}


def restore_asset(row, cache):
    target = cache / row['path']
    target.parent.mkdir(parents=True, exist_ok=True)
    if not target.exists():
        request = urllib.request.Request(row['url'], headers={'User-Agent': 'OrreCloudBootstrap/1'})
        temporary = target.with_suffix(target.suffix + '.part')
        with urllib.request.urlopen(request, timeout=120) as response, temporary.open('wb') as stream:
            size = 0
            while chunk := response.read(1024 * 1024):
                size += len(chunk)
                if size > row['size']:
                    raise RuntimeError('取得サイズが上限を超えました: ' + row['path'])
                stream.write(chunk)
        if temporary.stat().st_size != row['size'] or hashlib.sha256(temporary.read_bytes()).hexdigest() != row['sha256']:
            raise RuntimeError('取得物のサイズ/SHA256不一致: ' + row['path'])
        temporary.replace(target)
    if target.stat().st_size != row['size'] or hashlib.sha256(target.read_bytes()).hexdigest() != row['sha256']:
        raise RuntimeError('保存済み取得物のサイズ/SHA256不一致: ' + row['path'])
    print('サイズとSHA256一致: ' + row['path'], flush=True)
    return {'path': row['path'], 'sha256': row['sha256'], 'size': row['size']}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--cache', required=True, type=Path)
    parser.add_argument('--full', action='store_true', help='5本体・Swift依存・サブモジュールを復元')
    parser.add_argument('--assets', choices=('none', 'language', 'all'), default='language')
    args = parser.parse_args()
    cache = args.cache.resolve()
    if cache == ROOT or ROOT.is_relative_to(cache) or cache.is_relative_to(ROOT):
        raise ValueError('公開リポジトリの外に専用キャッシュを指定してください')
    cache.mkdir(parents=True, exist_ok=True)
    lock = json.loads(LOCK.read_text(encoding='utf-8'))
    result = {'repositories': [], 'assets': [], 'complete': False}
    report = cache / '復元結果.json'
    try:
        for row in lock['repositories']:
            if row['kind'] == 'submodule' or (not args.full and not row['native']):
                continue
            result['repositories'].append(restore_repo(row, cache))
            if args.full:
                target = cache / row['path']
                command(['git', '-c', 'core.autocrlf=false', 'submodule', 'update', '--init', '--recursive', '--depth=1'], target)
        if args.full:
            for row in lock['repositories']:
                if row['kind'] == 'submodule':
                    target = cache / row['path']
                    if command(['git', 'rev-parse', 'HEAD'], target) != row['commit'] or command(['git', 'rev-parse', 'HEAD^{tree}'], target) != row['tree']:
                        raise RuntimeError('サブモジュールの固定版不一致: ' + row['path'])
                    command(['git', 'fsck', '--full', '--no-dangling'], target)
                    result['repositories'].append({'path': row['path'], 'commit': row['commit'], 'tree': row['tree']})
        for row in lock['assets']:
            if args.assets == 'all' or (args.assets == 'language' and row['kind'] == 'language'):
                result['assets'].append(restore_asset(row, cache))
        result['complete'] = True
    finally:
        report.write_text(json.dumps(result, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print('復元完了。取得範囲の記録: ' + str(report))


if __name__ == '__main__':
    main()

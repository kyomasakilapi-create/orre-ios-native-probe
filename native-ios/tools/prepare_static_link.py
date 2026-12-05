"""全XDの既知の重複定義を、固定した上流提供元へ明示的に結び付ける。ローカル専用生成物。"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import subprocess
from function_providers import resolve
from xd_static_tools import compiler
from rewrite_ios_ir import IOS_TRIPLE
from xd_win64_ir import WIN64_TARGET


def sha(path): return hashlib.sha256(path.read_bytes()).hexdigest()


def prepare(root, clang=None, target=IOS_TRIPLE):
    root = Path(root).resolve()
    original = root / 'build/native-ios-xd-audit'
    stamp = original / 'target.txt'
    if (stamp.read_text(encoding='utf-8').strip() if stamp.is_file() else IOS_TRIPLE) != target:
        raise ValueError('リンク準備のターゲットが一致しません')
    output = root / 'build/native-ios-xd-link-prepared'
    output.mkdir(parents=True, exist_ok=True)
    order = [line.split(' = ', 1)[1] for line in
             (root / 'build/native-port-xd-pin/build/xd-game/build.ninja').read_text(encoding='utf-8').splitlines()
             if line.startswith('  unit = ')]
    if len(order) != 552: raise ValueError('固定版の552単位と一致しません')
    texts = {unit: (original / unit / 'ios.ll').read_text(encoding='utf-8') for unit in order}
    prepared, providers = resolve(texts.items(), coff=target == WIN64_TARGET)
    clang = compiler(root, clang)

    def one(unit):
        changed = prepared[unit] != texts[unit]
        source = original / unit / 'ios.ll'; obj = original / unit / 'ios.o'
        if changed:
            work = output / unit; work.mkdir(exist_ok=True)
            source = work / 'ios.ll'; obj = work / 'ios.o'
            source.write_text(prepared[unit], encoding='utf-8', newline='\n')
            result = subprocess.run([*clang, '--no-default-config', '--target=' + target,
                                     '-O2', '-ffp-contract=off', '-fno-stack-protector', '-Wno-override-module',
                                     '-c', str(source), '-o', str(obj)], capture_output=True)
            (work / 'compile.log').write_bytes(result.stdout + result.stderr)
            if result.returncode: raise RuntimeError(unit + ': ' + result.stderr.decode('utf-8', errors='replace')[-1200:])
        return {'単位': unit, '変更あり': changed, '元IRのSHA256': sha(original / unit / 'ios.ll'),
                '元オブジェクトのSHA256': sha(original / unit / 'ios.o'),
                'オブジェクト': obj.relative_to(root).as_posix(), 'SHA256': sha(obj)}

    with ThreadPoolExecutor(max_workers=4) as pool: objects = list(pool.map(one, order))
    result = {'方針': '固定版に照合した強い定義を明示的に選択する。', '提供元の選択件数': len(providers),
              'ターゲット': target, '単位数': len(objects), '再生成単位数': sum(row['変更あり'] for row in objects),
              '提供元': providers, '単位別': objects, 'ゲーム起動': 'この生成処理では未実施'}
    (output / 'manifest.json').write_text(json.dumps(result, ensure_ascii=False, indent=2) + '\n', encoding='utf-8', newline='\n')
    print(json.dumps({key: value for key, value in result.items() if key not in ('単位別', '提供元')}, ensure_ascii=False, indent=2))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__); parser.add_argument('--root', required=True)
    parser.add_argument('--clang', help='Clangのコマンド。例: zig clang')
    parser.add_argument('--target', choices=(IOS_TRIPLE, WIN64_TARGET), default=IOS_TRIPLE)
    args = parser.parse_args()
    prepare(args.root, args.clang, args.target)

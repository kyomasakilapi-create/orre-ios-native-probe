"""既知の重複定義を、ゲームごとの固定した上流提供元へ結び付ける。ローカル専用生成物。"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import subprocess
from function_providers import PINNED, resolve
from static_source_plan import source_plan
from xd_static_tools import compiler


COLOSSEUM_PROVIDERS = {
    **{name: ('hsd_class', 2) for name in ('ClassInfoInit', '_hsdClassAlloc', '_hsdClassAmnesia',
                                           '_hsdClassDestroy', '_hsdClassInit', '_hsdClassRelease',
                                           'hsdInitClassInfo', 'hsdIsDescendantOf')},
    **{name: ('musyx_runtime_synth_adsr', 20) for name in ('__fpclassifyf', 'cosf', 'fabs', 'sinf', 'sqrtf', 'tanf')},
    'GSfilterCreate': ('game_gs_dvd_r47_prefix', 2),
    'GStextureGetGXformat': ('game_gs_texture_getters_exact_800EF3E0', 3),
    'fn_80012858': ('game_gs_range_80011EA4', 2),
    'fn_800D6A80': ('game_gs_gfx_candidate_800D67BC', 2),
    'pokemonCheckRare': ('game_pokemon_range_exact_801248C4', 2),
    'pokemonGetSex': ('game_pokemon_range_exact_801229F4', 2),
}
# 原作本体と上流の追加単位で、引数や戻り値が異なる。ABIを確定するまで両定義をリンクエラーに残す。
COLOSSEUM_UNRESOLVED = {'fn_80193AF0', 'fn_80193B10'}


def sha(path): return hashlib.sha256(path.read_bytes()).hexdigest()


def prepare(root, clang=None, *, game='xd'):
    root = Path(root).resolve()
    if game not in ('xd', 'colosseum'): raise ValueError('ゲームが対応範囲外です')
    xd = game == 'xd'
    original = root / f'build/native-ios-{game}-audit'
    output = root / f'build/native-ios-{game}-link-prepared'
    output.mkdir(parents=True, exist_ok=True)
    build = root / f'build/native-port-{game}-pin' / ('build/xd-game' if xd else 'build')
    order = [row['unit'] for row in source_plan(build)]
    expected = 552 if xd else 1633
    if len(order) != expected: raise ValueError(f'固定版の{expected}単位と一致しません')
    if not xd:
        report = json.loads((root / 'reports/native-ios-colosseum-static-audit.json').read_text(encoding='utf-8'))
        if report['集計'] != {'iOSオブジェクト生成成功': expected} or not report['追加データ計画の適用']:
            raise ValueError('GC6E01の全単位に追加データ計画を適用した最新の検査が必要です')
    texts = {unit: (original / unit / 'ios.ll').read_text(encoding='utf-8') for unit in order}
    unresolved = () if xd else COLOSSEUM_UNRESOLVED
    prepared, providers = resolve(texts.items(), PINNED if xd else COLOSSEUM_PROVIDERS, unresolved=unresolved)
    clang = compiler(root, clang)

    def one(unit):
        changed = prepared[unit] != texts[unit]
        source = original / unit / 'ios.ll'; obj = original / unit / 'ios.o'
        if changed:
            work = output / unit; work.mkdir(exist_ok=True)
            source = work / 'ios.ll'; obj = work / 'ios.o'
            source.write_text(prepared[unit], encoding='utf-8', newline='\n')
            result = subprocess.run([*clang, '--no-default-config', '--target=arm64-apple-ios17.4.0',
                                     '-O2', '-ffp-contract=off', '-fno-stack-protector', '-Wno-override-module',
                                     '-c', str(source), '-o', str(obj)], capture_output=True)
            (work / 'compile.log').write_bytes(result.stdout + result.stderr)
            if result.returncode: raise RuntimeError(unit + ': ' + result.stderr.decode('utf-8', errors='replace')[-1200:])
        hashes = {'単位': unit, '変更あり': changed, '元IRのSHA256': sha(original / unit / 'ios.ll'),
                  '元オブジェクトのSHA256': sha(original / unit / 'ios.o'),
                  'オブジェクト': obj.relative_to(root).as_posix(), 'SHA256': sha(obj)}
        if not xd:
            hashes['生成IRのSHA256'] = sha(source)
        return hashes

    with ThreadPoolExecutor(max_workers=4) as pool: objects = list(pool.map(one, order))
    result = {'方針': f'固定版の上流リンクと同じ最初の強い定義を{len(providers)}関数だけ明示的に選択。未解決は隠さない',
              '単位数': len(objects), '再生成単位数': sum(row['変更あり'] for row in objects),
              '提供元': providers, '単位別': objects, 'ゲーム起動': '未実装'}
    if unresolved:
        result['ABI不一致を残した重複'] = sorted(unresolved)
    (output / 'manifest.json').write_text(json.dumps(result, ensure_ascii=False, indent=2) + '\n', encoding='utf-8', newline='\n')
    print(json.dumps({key: value for key, value in result.items() if key not in ('単位別', '提供元')}, ensure_ascii=False, indent=2))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__); parser.add_argument('--root', required=True)
    parser.add_argument('--game', choices=('xd', 'colosseum'), default='xd')
    parser.add_argument('--clang', help='Clangのコマンド。例: zig clang')
    args = parser.parse_args()
    prepare(args.root, args.clang, game=args.game)

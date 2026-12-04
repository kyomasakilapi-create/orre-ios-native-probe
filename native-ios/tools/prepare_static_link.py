"""既知の重複定義を、ゲームごとの固定した上流提供元へ結び付ける。ローカル専用生成物。"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import re
import subprocess
from function_providers import PINNED, definitions, resolve
from static_source_plan import source_plan
from symbol_bindings import Scalar, Signature, parse_signature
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
POINTER, WORD, VOID = Scalar('ptr'), Scalar('i32'), Scalar('void')
COLOSSEUM_HSD = {
    'fn_80193AF0': (0x80193AF0, Signature(VOID, (POINTER, WORD)), Signature(VOID, (POINTER,))),
    'fn_80193B10': (0x80193B10, Signature(POINTER, (WORD,)), Signature(VOID, (POINTER,))),
}


def keep_colosseum_hsd(texts, functions, registry):
    """原作側の宣言・呼び出しと一致する提供元を保持し、未使用の上流追加定義だけを外す。"""
    late = 'port_hsd_class_extra'
    edits = []
    for name, (address, retail, extra) in COLOSSEUM_HSD.items():
        reference = re.compile(r'@(?:"' + name + r'"|' + name + r')(?![-\w.$])')
        if functions.get(name) != address or re.search(r'\b' + name + r'\b', registry):
            raise ValueError('GC6E01のHSDアドレスまたは追加登録が一致しません: ' + name)
        found = [definition for unit, text in texts.items() if reference.search(text)
                 for definition in definitions(unit, text) if definition.name == name]
        if ([(item.unit, parse_signature(item.header)[1]) for item in found] !=
                [('hsd_class', retail), (late, extra)]):
            raise ValueError('GC6E01のHSD提供元またはABIが一致しません: ' + name)
        original, isolated = found
        if len(reference.findall(texts[late])) != 1:
            raise ValueError('削除するHSDの追加定義が参照されています: ' + name)
        for unit, text in texts.items():
            if unit == late or not reference.search(text):
                continue
            for line in text.splitlines():
                match = reference.search(line)
                if not match or line == original.header:
                    continue
                direct = (line.startswith('declare ') or re.search(r'\bcall\b', line[:match.start()]))
                if (not direct or len(reference.findall(line)) != 1 or not line[match.end():].startswith('(') or
                        parse_signature(line) != (name, retail)):
                    raise ValueError('GC6E01のHSD呼び出しまたは参照が一致しません: ' + name)
        edits.append((isolated.start, isolated.end))
    text = texts[late]
    for start, end in sorted(edits, reverse=True):
        text = text[:start] + text[end:]
    return {**texts, late: text}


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
    retained = texts
    if not xd:
        symbols = json.loads((build / 'syms_main.json').read_text(encoding='utf-8'))
        registry = (root / 'build/native-ios-colosseum-extra/registry.c').read_text(encoding='utf-8')
        retained = keep_colosseum_hsd(texts, symbols['funcs'], registry)
    prepared, providers = resolve(retained.items(), PINNED if xd else COLOSSEUM_PROVIDERS)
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
    if not xd:
        result['参照のない追加定義を除外'] = sorted(COLOSSEUM_HSD)
    (output / 'manifest.json').write_text(json.dumps(result, ensure_ascii=False, indent=2) + '\n', encoding='utf-8', newline='\n')
    print(json.dumps({key: value for key, value in result.items() if key not in ('単位別', '提供元')}, ensure_ascii=False, indent=2))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__); parser.add_argument('--root', required=True)
    parser.add_argument('--game', choices=('xd', 'colosseum'), default='xd')
    parser.add_argument('--clang', help='Clangのコマンド。例: zig clang')
    args = parser.parse_args()
    prepare(args.root, args.clang, game=args.game)

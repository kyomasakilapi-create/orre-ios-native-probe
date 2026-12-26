"""固定版の検証済みARM64 IRから、追加データ配置と初期化登録を生成する。ROMは使わない。"""
import argparse
import hashlib
import json
import struct
from pathlib import Path
from colosseum_symbol_refs import data_references as colosseum_data
from extra_data import ExtraPool, BASE, FUNCTION_BASE
from static_source_plan import source_plan
from symbol_bindings import parse_signature, word_signature
from xd_symbol_refs import data_references

HSD_CLASS_DUPLICATE = ('port_hsd_class_extra', 'colo.port_hsd_class_extra.fn_801938FC', 0x801938FC)


def scope_colosseum_class_initializer(unit, functions):
    # The extra initializer writes to a different record. Let ExtraPool give
    # it a synthetic function ID instead of using the original DOL address.
    extra_unit, name, address = HSD_CLASS_DUPLICATE
    if unit == extra_unit:
        if functions.pop(name, None) != address:
            raise ValueError('GC6E01 HSD追加クラス初期化の固定番地が一致しません')


def bind_colosseum_extra_class(pool):
    unit, name, dol_address = HSD_CLASS_DUPLICATE
    entry = pool.modules[unit]['data'].get('hsdClass')
    if not entry or entry.owner != unit or entry.alignment < 4 or len(entry.data) < 4:
        raise ValueError('GC6E01 HSD追加クラスの初期化欄が見つかりません')
    offset = entry.address - BASE
    # This field reaches the packed extra data as a fixed guest word.
    if struct.unpack_from('>I', pool.blob, offset)[0] != dol_address:
        raise ValueError('GC6E01 HSD追加クラスの初期化欄が固定番地と一致しません')
    extra_address = pool.address(unit, name, '追加HSDクラス初期化')
    if extra_address < FUNCTION_BASE:
        raise ValueError('GC6E01 HSD追加クラスに独自の関数番地がありません')
    struct.pack_into('>I', pool.blob, offset, extra_address)


def build(root, port, *, game='xd'):
    root, port = Path(root).resolve(), Path(port).resolve()
    if not port.is_relative_to(root / 'build'): raise ValueError('build内の作業用コピーを指定してください')
    if game not in ('xd', 'colosseum'): raise ValueError('ゲームが対応範囲外です')
    xd = game == 'xd'
    source = port / ('build/xd-game' if xd else 'build')
    units = source_plan(source)
    symbols = {}
    pool = ExtraPool()
    inputs = {}
    for row in units:
        unit = row['unit']
        work = root / f'build/native-ios-{game}-audit' / unit
        text = (work / 'arm.ll').read_text(encoding='utf-8')
        report = json.loads((work / 'rewrite.json').read_text(encoding='utf-8'))
        table = Path(row['syms'])
        if table not in symbols:
            symbols[table] = json.loads(table.read_text(encoding='utf-8'))
        syms = symbols[table]
        data = data_references(syms, report, row['srcpath']) if xd else colosseum_data(syms, report, row['srcpath'], text)
        functions = {**syms['funcs'], **report.get('cxxfn', {}), **report.get('localfn', {})}
        if not xd:
            scope_colosseum_class_initializer(unit, functions)
        known = {**functions, **data}
        pool.collect(unit, text, known, known_functions=functions)
        inputs[unit] = hashlib.sha256(text.encode()).hexdigest()
    pool.finalize()
    output = root / f'build/native-ios-{game}-extra'
    output.mkdir(exist_ok=True)
    modules = {}
    for row in units:
        unit = row['unit']
        text, addresses, aliases = pool.prepare(unit)
        (output / (unit + '.ll')).write_text(text, encoding='utf-8', newline='\n')
        modules[unit] = {'data': addresses, 'aliases': sorted(aliases)}
    # The fixed GC6E01 link adapters use the function IDs allocated above.
    # Append the extra HSD initializer after those IDs have been assigned.
    if not xd:
        bind_colosseum_extra_class(pool)
    signatures = {}
    for unit, module in pool.modules.items():
        for line in module['text'].splitlines():
            if not line.startswith(('define ', 'declare ')):
                continue
            try:
                name, signature = parse_signature(line)
            except ValueError:
                continue
            if (unit, name) in pool.functions:
                signatures[unit, name] = word_signature(signature)
    (output / 'extra.bin').write_bytes(pool.blob)
    (output / 'registry.c').write_text(pool.registry_c(signatures), encoding='utf-8', newline='\n')
    plan = {'base': BASE, 'size': len(pool.blob), 'sha256': hashlib.sha256(pool.blob).hexdigest(),
            'function_base': FUNCTION_BASE, 'synthetic_functions': len(pool.functions),
            'constructors': len(pool.constructors), 'relocations': len(pool.relocations),
            'definitions': len(pool.entries), 'modules': modules, 'inputs': inputs,
            'function_references': {kind: sorted(refs) for kind, refs in pool.function_references.items()}}
    (output / 'plan.json').write_text(json.dumps(plan, indent=2) + '\n', encoding='utf-8')
    print(json.dumps({'段階': '追加データと初期化登録の生成。実行は未実施', '単位数': len(units),
                      '追加データ定義': len(pool.entries), 'バイト数': len(pool.blob),
                      'ポインター再配置': len(pool.relocations), '初期化関数': len(pool.constructors),
                      '独自IDの関数': len(pool.functions), 'SHA256': plan['sha256']}, ensure_ascii=False, indent=2))
    return output


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', required=True)
    parser.add_argument('--port', required=True)
    parser.add_argument('--game', choices=('xd', 'colosseum'), default='xd')
    args = parser.parse_args()
    build(args.root, args.port, game=args.game)

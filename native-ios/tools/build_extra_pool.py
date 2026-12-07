"""固定版XDの検証済みARM64 IRから、追加データ配置と初期化登録を生成する。ROMは使わない。"""
import argparse
import hashlib
import json
from pathlib import Path
import re
from extra_data import ExtraPool, BASE, FUNCTION_BASE
from symbol_bindings import parse_signature, word_signature
from xd_symbol_refs import data_references


def build(root, port):
    root, port = Path(root).resolve(), Path(port).resolve()
    if not port.is_relative_to(root / 'build'): raise ValueError('build内の作業用コピーを指定してください')
    units, paths, current = [], {}, None
    for line in (port / 'build/xd-game/build.ninja').read_text(encoding='utf-8-sig').splitlines():
        if line.startswith('  unit = '):
            current = line.split(' = ', 1)[1]; units.append(current)
        elif line.startswith('  srcpath = ') and current: paths[current] = line.split(' = ', 1)[1]
    syms = json.loads((port / 'build/xd-game/syms_main.json').read_text(encoding='utf-8'))
    pool = ExtraPool()
    inputs = {}
    for unit in units:
        work = root / 'build/native-ios-xd-audit' / unit
        text = (work / 'arm.ll').read_text(encoding='utf-8')
        report = json.loads((work / 'rewrite.json').read_text(encoding='utf-8'))
        functions = {**syms['funcs'], **report.get('cxxfn', {}), **report.get('localfn', {})}
        known = {**functions, **data_references(syms, report, paths[unit])}
        pool.collect(unit, text, known, known_functions=functions)
        inputs[unit] = hashlib.sha256(text.encode()).hexdigest()
    pool.finalize()
    output = root / 'build/native-ios-xd-extra'
    output.mkdir(exist_ok=True)
    modules = {}
    signatures = {}
    for unit in units:
        text, addresses, aliases = pool.prepare(unit)
        (output / (unit + '.ll')).write_text(text, encoding='utf-8', newline='\n')
        modules[unit] = {'data': addresses, 'aliases': sorted(aliases)}
        for line in pool.modules[unit]['text'].splitlines():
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
    args = parser.parse_args()
    build(args.root, args.port)

"""GC6E01の照明記述子を原作のBE形式から固定GXの入力へ渡す。"""
import hashlib
import re
import subprocess

from colosseum_renderer_ir import compile_abi_sources
from extra_data import replace_symbols
from symbol_bindings import Scalar, Signature, parse_signature


PTR, WORD, FLOAT, VOID = map(Scalar, ('ptr', 'i32', 'float', 'void'))
LIGHT_ABI = {name: Signature(VOID, (PTR, *arguments)) for name, arguments in {
    'GXInitLightColor': (WORD,), 'GXInitLightAttn': (FLOAT,) * 6,
    'GXInitLightSpot': (FLOAT, WORD), 'GXInitLightDistAttn': (FLOAT, FLOAT, WORD),
    'GXInitLightPos': (FLOAT,) * 3, 'GXInitLightDir': (FLOAT,) * 3, 'GXLoadLightObjImm': (WORD,),
}.items()}
LIGHT_TARGETS = {name: 'orre_gc6e01_' + name for name in LIGHT_ABI}
NATIVE_ABI = {**LIGHT_ABI, 'GXInitLightColor': Signature(VOID, (PTR, Scalar('i64')))}
UNITS = {'hsd_initialize', 'hsd_lobj'}
REFERENCE = re.compile(r'@(' + '|'.join(LIGHT_ABI) + r')(?![-\w.$])')


def adapt_light_calls(unit, text):
    names = set()
    for line in text.splitlines():
        if not (reference := REFERENCE.search(line)):
            continue
        name = reference[1]
        if (unit not in UNITS or not line[reference.end():].startswith('(') or
                not (line.startswith('declare ') or re.search(r'\bcall\b', line[:reference.start()])) or
                parse_signature(line) != (name, LIGHT_ABI[name])):
            raise ValueError(f'{unit}: GX照明呼出しの型が一致しません: {name}')
        names.add(name)
    return replace_symbols(text, {name: LIGHT_TARGETS[name] for name in names}), names


def checked_definitions(source, names, keyword):
    result = {}
    references = re.compile(r'@(' + '|'.join(names) + r')\(')
    for line in source.splitlines():
        if line.startswith(keyword) and references.search(line):
            name, signature = parse_signature(line)
            if name in result:
                raise ValueError(f'GX照明関数の定義が重複しています: {name}')
            result[name] = signature
    return result


def build_gx_light_providers(units, native, port, output, clang, headers, cxx_headers):
    work = output / 'gx-light-providers'
    work.mkdir(exist_ok=True)
    bridge = native / 'renderer-check/colosseum_gx_light.cpp'
    sdk = port / 'ext/sms_gx/src/gx_api.cpp'
    (_, native_ir), (_, bridge_ir) = compile_abi_sources(native, port, work, clang, headers, cxx_headers, (sdk, bridge))
    raw = native_ir.read_text(encoding='utf-8')
    adapter = bridge_ir.read_text(encoding='utf-8')
    if (checked_definitions(raw, NATIVE_ABI, 'define ') != NATIVE_ABI or
            checked_definitions(adapter, NATIVE_ABI, 'declare ') != NATIVE_ABI or
            checked_definitions(adapter, LIGHT_TARGETS.values(), 'define ') !=
            {LIGHT_TARGETS[name]: signature for name, signature in LIGHT_ABI.items()}):
        raise ValueError('GX照明と変換関数のiOS呼出し型が一致しません')

    command = [*clang, '--no-default-config', '--target=arm64-apple-ios17.4.0', '-O2',
               '-Wno-override-module', '-ffp-contract=off', '-fno-stack-protector', '-c']
    replacements, checked = {}, set()
    for unit, (path, expected) in units.items():
        data = path.read_bytes()
        if hashlib.sha256(data).hexdigest() != expected:
            raise ValueError(f'{unit}: GX照明接続前のIRが一致しません')
        updated, names = adapt_light_calls(unit, data.decode('utf-8'))
        if names:
            ir, obj = work / (unit + '.ll'), work / (unit + '.o')
            ir.write_text(updated, encoding='utf-8')
            subprocess.run([*command, ir, '-o', obj], check=True)
            replacements[unit] = obj
            checked.update(names)
    if replacements.keys() != UNITS or checked != LIGHT_ABI.keys():
        raise ValueError('固定版のGX照明呼出しをすべて照合できません')
    provider = bridge_ir.with_suffix('.o')
    subprocess.run([*command, bridge_ir, '-o', provider], check=True)
    return replacements, provider, {'functions': sorted(checked), 'rewritten_units': sorted(replacements)}

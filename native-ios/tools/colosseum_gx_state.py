"""GC6E01のGXスカラー呼び出しを、型を照合した既存レンダラーへ接続する診断。"""
import hashlib
import re
import subprocess

from colosseum_renderer_ir import compile_abi_sources
from extra_data import replace_symbols
from function_providers import NAME
from symbol_bindings import Scalar, Signature, binding_ir, parse_signature


BYTE = Scalar('i8', 'zeroext')
WORD = Scalar('i32')
VOID = Scalar('void')
FLAGS = ('GXSetAlphaUpdate', 'GXSetCoPlanar', 'GXSetColorUpdate', 'GXSetDither', 'GXSetZCompLoc',
         'GXSetNumIndStages')
# ここで扱う変換はSDKの符号なし8ビット型と32ビット型の間だけ。行列やコールバックは別途扱う。
STATE_TYPES = {
    **{name: ((BYTE,), (WORD,)) for name in FLAGS},
    'GXSetChanCtrl': ((WORD, BYTE, WORD, WORD, WORD, WORD, WORD), (WORD,) + (BYTE,) * 6),
    **{name: ((WORD,) * 3, (WORD, BYTE, BYTE)) for name in ('GXSetIndTexCoordScale', 'GXSetIndTexOrder')},
    **{name: ((WORD,) * 5, (WORD,) + (BYTE,) * 4) for name in ('GXSetTevAlphaIn', 'GXSetTevColorIn')},
    **{name: ((WORD, WORD, WORD, WORD, BYTE, WORD), (WORD,) + (BYTE,) * 5)
       for name in ('GXSetTevAlphaOp', 'GXSetTevColorOp')},
    'GXSetTevIndirect': ((WORD,) * 7 + (BYTE, BYTE, WORD), (WORD,) + (BYTE,) * 9),
    'GXSetTevOrder': ((WORD,) * 4, (WORD,) + (BYTE,) * 3),
    'GXSetZMode': ((BYTE, WORD, BYTE), (WORD, WORD, WORD)),
    'GXSetTexCoordGen2': ((WORD, WORD, WORD, WORD, BYTE, WORD), (WORD,) * 6),
    'GXSetDispCopyGamma': ((WORD,), (BYTE,)),
    **{name: ((BYTE, WORD), (WORD, WORD)) for name in ('GXSetLineWidth', 'GXSetPointSize')},
}
REFERENCES = re.compile(r'@(' + '|'.join(sorted(STATE_TYPES)) + r')(?![-\w.$])')
LOCAL = re.compile(r'\b(?:internal|private)\b')


def native_symbol(name):
    return 'orre_gc6e01_gx_state_' + name


def legacy_symbol(name):
    return native_symbol(name) + '_legacy'


def archive_symbol(name):
    return 'orre_sms_' + name if name == 'GXSetDispCopyGamma' else name


def isolate_provider(text):
    """接続対象だけを公開するリンク診断用オブジェクト。描画ランタイム全体の代わりには使わない。"""
    raw_names = {archive_symbol(name): name for name in STATE_TYPES}
    selected, output = set(), []
    for line in text.splitlines():
        if line.startswith('define '):
            match = NAME.search(line)
            if not match:
                raise ValueError('描画提供元の関数名を読み取れません')
            raw = match[1].strip('"')
            prefix = line[:match.start()]
            if raw in raw_names:
                name = raw_names[raw]
                if LOCAL.search(prefix) or name in selected or parse_signature(line) != (raw, Signature(VOID, STATE_TYPES[name][0])):
                    raise ValueError('GXスカラーの実装ABIが一致しません: ' + name)
                selected.add(name)
            elif not LOCAL.search(prefix):
                if re.search(r'\b(?:linkonce|weak|available_externally|hidden|protected|comdat)\w*\b', line):
                    raise ValueError('描画提供元に未対応のリンケージがあります: ' + raw)
                line = re.sub(r'^define (?:dso_local )?', 'define internal ', line)
        elif line.startswith('@') and not re.search(r' = (?:internal|private|external)\b', line):
            if not re.fullmatch(r'@__GXinBegin = (?:local_unnamed_addr )?global i8 0, align 1', line):
                raise ValueError('描画提供元に診断で隔離できないグローバル定義があります')
            line = line.replace(' = ', ' = internal ', 1)
        output.append(line)
    if selected != STATE_TYPES.keys():
        raise ValueError('GXスカラー関数の実装が不足しています')
    return replace_symbols('\n'.join(output) + '\n', {raw: native_symbol(name) for raw, name in raw_names.items()})


def adapt_imports(unit, text, *, renderer_archive=False):
    mapping, legacy = {}, set()
    for line in text.splitlines():
        references = list(REFERENCES.finditer(line))
        if not references:
            continue
        if len(references) != 1:
            raise ValueError(f'{unit}: GXスカラー呼び出しを一意に照合できません')
        match, = references
        name = match[1]
        if not line[match.end():].startswith('(') or not (line.startswith('declare ') or
                                                           re.search(r'\bcall\b', line[:match.start()])):
            raise ValueError(f'{unit}: GXスカラー関数の参照形式が一致しません: {name}')
        called, signature = parse_signature(line)
        native, alternate = (Signature(VOID, args) for args in STATE_TYPES[name])
        if called != name or signature not in (native, alternate):
            raise ValueError(f'{unit}: GXスカラー呼び出しABIが一致しません: {name}')
        target = archive_symbol(name) if renderer_archive else native_symbol(name)
        if signature == alternate:
            target = legacy_symbol(name)
            legacy.add(name)
        if mapping.setdefault(name, target) != target:
            raise ValueError(f'{unit}: GXスカラー関数の単位内の型が混在しています: {name}')
    return replace_symbols(text, mapping), mapping, legacy


def build_gx_state_providers(units, native, port, output, clang, headers, cxx_headers, *, renderer_archive=False):
    """renderer_archive時は検証済みの固定Metalアーカイブを呼び出し側でリンクする。"""
    work = output / ('gx-state-archive-providers' if renderer_archive else 'gx-state-providers')
    work.mkdir(exist_ok=True)
    source = port / 'ext/sms_gx/src/gx_api.cpp'
    (_, raw), = compile_abi_sources(native, port, work, clang, headers, cxx_headers, (source,))
    # アーカイブへつなぐ場合も、固定ソースから得た提供元のABIを同じ条件で照合する。
    isolated = isolate_provider(raw.read_text(encoding='utf-8'))
    providers = []
    if not renderer_archive:
        provider = work / 'gx-state.ll'
        provider.write_text(isolated, encoding='utf-8')
        providers.append(provider)
    bridge = work / 'legacy-widths.ll'
    declarations, wrappers = [], []
    for name, (native_args, legacy_args) in STATE_TYPES.items():
        expected, incoming = Signature(VOID, native_args), Signature(VOID, legacy_args)
        target = archive_symbol(name) if renderer_archive else native_symbol(name)
        declarations.append(expected.declaration(target))
        wrappers.append(binding_ir(legacy_symbol(name), incoming, target, expected, integer_adaptation=True))
    bridge.write_text('\n'.join(declarations) + '\n\n' + '\n'.join(wrappers), encoding='utf-8')
    providers.append(bridge)
    command = [*clang, '--no-default-config', '--target=arm64-apple-ios17.4.0', '-O2',
               '-Wno-override-module', '-ffp-contract=off', '-fno-stack-protector', '-c']

    replacements, selected, variants = {}, set(), set()
    for unit, (path, expected) in units.items():
        content = path.read_bytes()
        if hashlib.sha256(content).hexdigest() != expected:
            raise ValueError(f'{unit}: GXスカラー接続前のIRのハッシュが一致しません')
        original = content.decode('utf-8')
        updated, mapping, legacy = adapt_imports(unit, original, renderer_archive=renderer_archive)
        selected.update(mapping)
        variants.update(legacy)
        if updated != original:
            ir, obj = work / (unit + '.ll'), work / (unit + '.o')
            ir.write_text(updated, encoding='utf-8')
            subprocess.run([*command, ir, '-o', obj], check=True)
            replacements[unit] = obj
    if selected != STATE_TYPES.keys() or variants != STATE_TYPES.keys():
        raise ValueError('固定版GC6E01のGXスカラー呼び出し形式が不足しています')
    objects = [ir.with_suffix('.o') for ir in providers]
    for ir, obj in zip(providers, objects, strict=True):
        subprocess.run([*command, ir, '-o', obj], check=True)
    summary = {'checked_gx_imports': sorted(selected), 'width_adapters': sorted(variants),
               'rewritten_units': sorted(replacements), 'provider_source': 'gx_api.cpp'}
    if renderer_archive:
        summary['renderer_archive_imports'] = sorted(map(archive_symbol, selected))
    return replacements, objects, summary

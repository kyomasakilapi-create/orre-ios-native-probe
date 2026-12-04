"""固定版GC6E01のGX行列入力だけを、既存のエンディアン変換へ接続する。"""
from collections import Counter
import hashlib
import re
import subprocess

from colosseum_renderer_ir import compile_abi_sources
from extra_data import replace_symbols
from function_providers import NAME
from symbol_bindings import Scalar, Signature, parse_signature
from xd_battle_rules import select_rules


POSITION = 'GXLoadPosMtxImm'
NORMAL = 'GXLoadNrmMtxImm'
PROJECTION = 'GXSetProjection'
MATRICES = (POSITION, NORMAL, PROJECTION)
POINTER = Signature(Scalar('void'), (Scalar('ptr'), Scalar('i32')))
ADDRESS = Signature(Scalar('void'), (Scalar('i32'), Scalar('i32')))
POINTER_CALLS = {
    'dolphin_thp_THPDraw': {POSITION: 1, PROJECTION: 1},
    'game_gs_gfx_range_800D9AF0': {PROJECTION: 2},
    'game_psdisp': {POSITION: 2},
    'hsd_cobj': {PROJECTION: 4},
    'hsd_displayfunc': {POSITION: 1},
    'hsd_pobj': {POSITION: 4, NORMAL: 4},
    'hsd_shadow': {POSITION: 1},
}
ADDRESS_CALLS = {
    'game_gs_gfx_layer_candidate_800D7D90': {POSITION: 1},
    'game_gs_gfx_layer_exact_800D7A70': {POSITION: 1, NORMAL: 1},
    'game_gs_gfx_layer_exact_800D7E5C': {POSITION: 9, NORMAL: 9},
}
HOST_CALLS = {'port_pbrfx': {POSITION: 1}}
CALLS = {**POINTER_CALLS, **ADDRESS_CALLS, **HOST_CALLS}
REFERENCES = re.compile(r'@("?)(' + '|'.join(MATRICES) + r')\1(?![-\w.$])')
DIAGNOSTIC = 'orre_xd_report_renderer_fatal'
DIAGNOSTIC_ABI = Signature(Scalar('void'), (Scalar('ptr'), Scalar('ptr')))
BRIDGE_IMPORTS = {*MATRICES, 'orre_renderer_memory_window', 'orre_guest_checked', 'orre_xd_startup_diagnostic',
                  'abort', 'memcpy'}


def bridge_symbol(name, suffix=''):
    return 'orre_gc6e01_gx_matrix_' + name + suffix


def adapt_matrix_imports(unit, text):
    expected = CALLS.get(unit, {})
    signature = ADDRESS if unit in ADDRESS_CALLS else POINTER
    suffix = '_guest_address' if unit in ADDRESS_CALLS else '_native' if unit in HOST_CALLS else ''
    declaration, calls = Counter(), Counter()
    for line in text.splitlines():
        matches = list(REFERENCES.finditer(line))
        if not matches:
            continue
        if len(matches) != 1:
            raise ValueError(f'{unit}: GX行列の参照を一意に照合できません')
        match, = matches
        name = match[2]
        is_declaration = line.startswith('declare ')
        if (name not in expected or match[1] or not line[match.end():].startswith('(') or
                not (is_declaration or re.search(r'\bcall\b', line[:match.start()])) or
                parse_signature(line) != (name, signature)):
            raise ValueError(f'{unit}: 固定版のGX行列呼出しと型が一致しません: {name}')
        (declaration if is_declaration else calls)[name] += 1
    if dict(calls) != expected or declaration != Counter(expected.keys()):
        raise ValueError(f'{unit}: 固定版のGX行列呼出し件数が一致しません')
    return replace_symbols(text, {name: bridge_symbol(name, suffix) for name in expected})


def check_abi(text, kind, signatures):
    seen = set()
    for line in text.splitlines():
        if not line.startswith(kind + ' ') or not (match := NAME.search(line)):
            continue
        name = match[1].strip('"')
        if name not in signatures:
            continue
        prefix = line[:match.start()]
        if (name in seen or re.search(r'\b(?:internal|private|weak|linkonce|available_externally|hidden|protected)\w*\b', prefix) or
                parse_signature(line) != (name, signatures[name])):
            raise ValueError('GX行列提供元のABIが一致しません: ' + name)
        seen.add(name)
    if seen != signatures.keys():
        raise ValueError('GX行列の提供元または宣言が不足しています: ' + ', '.join(sorted(signatures.keys() - seen)))


def matrix_bridge_ir(shared, renderer):
    sdk = {name: POINTER for name in MATRICES}
    names = {'orre_xd_' + name: bridge_symbol(name) for name in MATRICES}
    check_abi(renderer, 'define', sdk)
    check_abi(shared, 'define', dict.fromkeys(names, POINTER))
    check_abi(shared, 'declare', {**sdk, DIAGNOSTIC: DIAGNOSTIC_ABI})
    selected = replace_symbols(select_rules(shared, names.keys()), names)
    # XDのFIFO提供元を持ち込まず、同じ範囲検査の診断とabortを保つ。
    selected, count = re.subn(r'^declare [^\n]* @' + DIAGNOSTIC + r'\([^\n]+\)[^\n]*\n', '', selected, flags=re.M)
    if count != 1:
        raise ValueError('GX行列の範囲外診断を一意に分離できません')
    diagnostic = bridge_symbol('report_invalid')
    selected = replace_symbols(selected, {DIAGNOSTIC: diagnostic})
    helpers = [f'''declare void @orre_xd_startup_diagnostic(ptr)
define internal void @{diagnostic}(ptr %message, ptr %caller) {{
  call void @orre_xd_startup_diagnostic(ptr %message)
  ret void
}}''']
    for name in (POSITION, NORMAL):
        helpers.append(f'''define void @{bridge_symbol(name, '_guest_address')}(i32 %address, i32 %index) {{
  %pointer = inttoptr i32 %address to ptr
  call void @{bridge_symbol(name)}(ptr %pointer, i32 %index)
  ret void
}}''')
    helpers.append(f'''define void @{bridge_symbol(POSITION, '_native')}(ptr %pointer, i32 %index) {{
  call void @{POSITION}(ptr %pointer, i32 %index)
  ret void
}}''')
    return selected + '\n' + '\n\n'.join(helpers) + '\n'


def check_bridge_ir(text):
    expected = {**{bridge_symbol(name): POINTER for name in MATRICES},
                **{bridge_symbol(name, '_guest_address'): ADDRESS for name in (POSITION, NORMAL)},
                bridge_symbol(POSITION, '_native'): POINTER}
    check_abi(text, 'define', expected)
    check_abi(text, 'declare', dict.fromkeys(MATRICES, POINTER))
    exports, imports = set(), set()
    for line in text.splitlines():
        if line.startswith('@') and '= external' in line:
            raise ValueError('GX行列橋渡しに外部グローバル参照があります')
        if not line.startswith(('define ', 'declare ')) or not (match := NAME.search(line)):
            continue
        name = match[1].strip('"')
        if line.startswith('define ') and not re.search(r'\b(?:internal|private)\b', line[:match.start()]):
            exports.add(name)
        if line.startswith('declare ') and not name.startswith('llvm.'):
            imports.add(name)
    if exports != expected.keys() or imports - BRIDGE_IMPORTS:
        raise ValueError('GX行列橋渡しに想定外の入出力があります: ' + ', '.join(sorted(imports - BRIDGE_IMPORTS)))


def build_gx_matrix_input_providers(units, native, port, output, clang, headers, cxx_headers):
    """戻り値は差分オブジェクト、信頼済み橋渡しオブジェクト、件数の記録。"""
    if not CALLS.keys() <= units.keys():
        raise ValueError('固定版GC6E01のGX行列呼出し単位が不足しています')
    work = output / 'gx-matrix-inputs'
    work.mkdir(exist_ok=True)
    sources = (native / 'renderer-check/xd_gx_matrices.cpp', port / 'ext/sms_gx/src/gx_api.cpp')
    (_, shared), (_, renderer) = compile_abi_sources(native, port, work, clang, headers, cxx_headers, sources)
    ir = work / 'gx-matrix-bridge.ll'
    ir.write_text(matrix_bridge_ir(shared.read_text(encoding='utf-8'), renderer.read_text(encoding='utf-8')), encoding='utf-8')
    command = [*clang, '--no-default-config', '--target=arm64-apple-ios17.4.0', '-O2',
               '-Wno-override-module', '-ffp-contract=off', '-fno-stack-protector']
    optimized = work / 'gx-matrix-provider.ll'
    subprocess.run([*command, '-S', '-emit-llvm', ir, '-o', optimized], check=True)
    check_bridge_ir(optimized.read_text(encoding='utf-8'))
    provider = optimized.with_suffix('.o')
    subprocess.run([*command, '-c', optimized, '-o', provider], check=True)

    replacements = {}
    for unit, (path, expected) in units.items():
        data = path.read_bytes()
        if hashlib.sha256(data).hexdigest() != expected:
            raise ValueError(f'{unit}: GX行列接続前のIRのハッシュが一致しません')
        original = data.decode('utf-8')
        updated = adapt_matrix_imports(unit, original)
        if updated != original:
            ir, obj = work / (unit + '.ll'), work / (unit + '.o')
            ir.write_text(updated, encoding='utf-8')
            subprocess.run([*command, '-c', ir, '-o', obj], check=True)
            replacements[unit] = obj
    return replacements, [provider], {
        'rewritten_units': sorted(replacements),
        'guest_pointer_calls': sum(sum(counts.values()) for counts in POINTER_CALLS.values()),
        'guest_address_calls': sum(sum(counts.values()) for counts in ADDRESS_CALLS.values()),
        'host_pointer_calls': sum(sum(counts.values()) for counts in HOST_CALLS.values()),
        'renderer_archive_imports': sorted(MATRICES),
    }

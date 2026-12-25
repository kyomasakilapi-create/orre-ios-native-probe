"""HSDの原作GXInitを、ゲスト用FIFO記述子を返す実装へ接続する。"""
import hashlib
import re
import subprocess

from colosseum_renderer_ir import compile_abi_sources
from extra_data import replace_symbols
from function_providers import NAME
from symbol_bindings import Scalar, Signature, binding_ir, parse_signature


UNIT = 'hsd_initialize'
OWNER = 'HSD_InitComponent'
ORIGINAL = 'GXInit'
PROVIDER = 'orre_xd_GXInit'
ABI = Signature(Scalar('ptr'), (Scalar('ptr'), Scalar('i32')))
REFERENCE = re.compile(r'@(?:"GXInit"|GXInit(?![-\w.$]))')
PIPE_TYPES = {'colo_wgpipe_i8': (Scalar('i8'), Scalar('i8', 'zeroext')),
              'colo_wgpipe_i32': (Scalar('i32'), Scalar('i32')),
              'colo_wgpipe_i16': (Scalar('i16'), Scalar('i16', 'zeroext'))}
PIPE_CALLS = {
    'hsd_pobj': (10, 6, 3), 'hsd_displayfunc': (6, 3, 0), 'hsd_shadow': (0, 3, 0),
    'game_gs_gfx_layer_exact_800D7230': (29, 11, 22), 'game_psdisp': (5, 5, 0), 'port_pbrfx': (4, 5, 0),
    'dolphin_thp_THPDraw': (0, 0, 20),
}


def adapt_fifo_writes(unit, text):
    expected = dict(zip(PIPE_TYPES, PIPE_CALLS.get(unit, (0, 0, 0)), strict=True))
    renames = {}
    for name, (original, _) in PIPE_TYPES.items():
        refs = [line for line in text.splitlines() if re.search(r'@"?' + name + r'"?\b', line)]
        declarations = [line for line in refs if line.startswith('declare ')]
        calls = [line for line in refs if line.lstrip().startswith('call void ')]
        abi = Signature(Scalar('void'), (original,))
        if (len(refs) != len(declarations) + len(calls) or len(declarations) != bool(expected[name]) or
                len(calls) != expected[name] or any(parse_signature(line) != (name, abi) for line in refs)):
            raise ValueError(f'{unit}: 固定版FIFO書込みの呼出し数またはABIが一致しません: {name}')
        if refs:
            renames[name] = 'orre_gc6e01_' + name
    return replace_symbols(text, renames)


def adapt_fifo_init(unit, text):
    owner = None
    calls = declarations = 0
    for line in text.splitlines():
        if line.startswith('define ') and (definition := NAME.search(line)):
            owner = definition[1].strip('"')
        matches = list(REFERENCE.finditer(line))
        if not matches:
            continue
        match = matches[0]
        if (unit != UNIT or len(matches) != 1 or match[0] != '@' + ORIGINAL or
                not line[match.end():].startswith('(') or
                parse_signature(line) != (ORIGINAL, ABI)):
            raise ValueError(f'{unit}: 固定版GXInitの参照と呼出ABIが一致しません')
        if line.startswith('declare '):
            declarations += 1
        elif owner == OWNER and re.fullmatch(r'\s*%[-\w.$]+ = call ptr ', line[:match.start()]):
            calls += 1
        else:
            raise ValueError(f'{unit}: 固定版GXInitの呼出位置が一致しません')
    if unit != UNIT:
        return text
    if (calls, declarations) != (1, 1):
        raise ValueError(f'{unit}: 固定版GXInitの宣言または呼出しの数が一致しません')
    return replace_symbols(text, {ORIGINAL: PROVIDER})


def build_gx_fifo_init_provider(units, native, port, output, clang, headers, cxx_headers):
    if UNIT not in units:
        raise ValueError(f'{UNIT}: 固定版GXInitの呼出元がありません')
    work = output / 'gx-fifo-init-provider'
    work.mkdir(exist_ok=True)
    sources = (native / 'renderer-check/xd_fifo.cpp', native / 'renderer-check/xd_fifo_sdk.cpp',
               native / 'core/guest_stack.c')
    programs = [ir for _, ir in compile_abi_sources(native, port, work, clang, headers, cxx_headers, sources)]
    sdk, = (ir for ir in programs if ir.stem == 'xd_fifo_sdk')
    for kind, name in (('define ', PROVIDER), ('declare ', ORIGINAL)):
        matches = [line for line in sdk.read_text(encoding='utf-8').splitlines()
                   if line.startswith(kind) and f'@{name}(' in line]
        if len(matches) != 1 or parse_signature(matches[0]) != (name, ABI):
            raise ValueError(f'{name}: 共有FIFOと描画アーカイブのGXInit ABIが一致しません')
    sdk_text = sdk.read_text(encoding='utf-8')
    pipe_wrappers = []
    for old_name, (original, native_argument) in PIPE_TYPES.items():
        provider = old_name.replace('colo_', 'orre_xd_', 1)
        source = Signature(Scalar('void'), (original,))
        target = Signature(Scalar('void'), (native_argument,))
        lines = [line for line in sdk_text.splitlines() if line.startswith('define ') and '@' + provider + '(' in line]
        if len(lines) != 1 or parse_signature(lines[0]) != (provider, target):
            raise ValueError(provider + ': 共有FIFO書込みのABIが一致しません')
        pipe_wrappers.extend((target.declaration(provider),
                              binding_ir('orre_gc6e01_' + old_name, source, provider, target)))
    pipe = work / 'colosseum-pipe-writes.ll'
    pipe.write_text('\n'.join(pipe_wrappers), encoding='utf-8')

    command = [*clang, '--no-default-config', '--target=arm64-apple-ios17.4.0', '-O2',
               '-Wno-override-module', '-ffp-contract=off', '-fno-stack-protector', '-c']
    replacements = {}
    for unit, (path, expected) in units.items():
        data = path.read_bytes()
        if hashlib.sha256(data).hexdigest() != expected:
            raise ValueError(f'{unit}: FIFO初期化接続前のIRのハッシュが一致しません')
        original = data.decode('utf-8')
        updated = adapt_fifo_writes(unit, adapt_fifo_init(unit, original))
        if updated != original:
            ir, obj = work / (unit + '.ll'), work / (unit + '.o')
            ir.write_text(updated, encoding='utf-8')
            subprocess.run([*command, ir, '-o', obj], check=True)
            replacements[unit] = obj
    if replacements.keys() != {UNIT, *PIPE_CALLS}:
        raise ValueError(f'{UNIT}: 固定版GXInitを共有FIFOへ接続できません')

    assembly = native / 'core/guest_stack_arm64.S'
    objects = []
    for source in (*programs, pipe, assembly):
        obj = (work / source.name).with_suffix('.o')
        subprocess.run([*command, source, '-o', obj], check=True)
        objects.append(obj)
    return replacements, objects, {'caller': OWNER, 'rewritten_unit': UNIT, 'provider': PROVIDER,
                                   'write_calls': sum(sum(counts) for counts in PIPE_CALLS.values()),
                                   'required_session_binding': 'orre_gc6e01_boot_session_bind'}

"""固定版GC6E01のREL接続を、原作シンボルの厳格リンクに加える。"""
import hashlib
import json
from pathlib import Path
import re
import subprocess

from build_colosseum_rel_hooks import UNIT, build as build_hooks
from symbol_bindings import Scalar, Signature, parse_signature
from xd_battle_rules import check_selected_rules, select_rules
from xd_static_tools import compiler, compiler_include


REL_SOURCES = ('colosseum_rel_layout', 'colosseum_rel_fingerprint', 'colosseum_rel_stage',
               'colosseum_rel_runtime', 'colosseum_rel_entry')
LINK_ROOTS = ('fn_8017F484', 'fn_8017F6B4', 'orre_gc6e01_rel_runtime_bind',
              'orre_gc6e01_rel_runtime_unbind', 'orre_gc6e01_rel_modules')
HOOK_ABIS = {
    'orre_gc6e01_rel_require_resource': (Signature(Scalar('void'), (Scalar('ptr'),) + (Scalar('i32'),) * 3), 3),
    'orre_gc6e01_rel_release_resource': (Signature(Scalar('i32'), (Scalar('ptr'),) + (Scalar('i32'),) * 2), 1),
}
HOOK_NAMES = re.compile(r'@(' + '|'.join(HOOK_ABIS) + r')\b')
FINGERPRINT = 'orre_disc_bytes_match_sha1'


def verify_hook_abis(original_calls, provider):
    calls = dict.fromkeys(HOOK_ABIS, 0)
    definitions, declarations = set(), set()
    for kind, text in (('provider', provider), ('hook', original_calls)):
        for line in text.splitlines():
            match = HOOK_NAMES.search(line)
            if not match:
                continue
            name = match[1]
            if parse_signature(line) != (name, HOOK_ABIS[name][0]):
                raise ValueError('固定版GC6E01のREL接続ABIが一致しません: ' + name)
            if kind == 'provider' and line.startswith('define ') and name not in definitions:
                definitions.add(name)
            elif kind == 'hook' and line.startswith('declare ') and name not in declarations:
                declarations.add(name)
            elif kind == 'hook' and re.search(r'\bcall\b', line[:match.start()]):
                calls[name] += 1
            else:
                raise ValueError('固定版GC6E01のREL接続の参照形式が一致しません: ' + name)
    if definitions != HOOK_ABIS.keys() or declarations != HOOK_ABIS.keys() or calls != {
            name: spec[1] for name, spec in HOOK_ABIS.items()}:
        raise ValueError('固定版GC6E01のREL接続の定義、宣言または呼出し数が一致しません')
    return calls


def build_fingerprint(core, zstd, output, command, flags):
    pins = json.loads(Path(__file__).with_name('zstd-pins.json').read_bytes())['files']
    for header in ('lib/zstd.h', 'lib/zstd_errors.h'):
        if hashlib.sha256((zstd / header).read_bytes()).hexdigest() != pins[header]:
            raise ValueError('REL照合のコンパイルに使用するZstandardヘッダーが固定版と一致しません')
    llvm = subprocess.check_output([*command, *flags, '-I' + str(zstd / 'lib'), '-Wno-deprecated-declarations',
                                    '-S', '-emit-llvm', core / 'disc_reader.c', '-o', '-'], text=True)
    selected = output / 'disc-fingerprint.ll'
    selected.write_text(select_rules(llvm, {FINGERPRINT}), encoding='utf-8')
    optimized = subprocess.check_output([*command, '-x', 'ir', '-S', '-emit-llvm', selected, '-o', '-'], text=True)
    check_selected_rules(optimized, {FINGERPRINT}, {'CC_SHA1', 'memcmp', 'bcmp'})
    selected.write_text(optimized, encoding='utf-8')
    return selected


def build_rel_link_providers(root, output, clang, core, headers, zstd, *, shared_disc_reader=False):
    # 登録表生成器は厳格リンクと同じ準備済みオブジェクト検査を使う。
    from build_colosseum_registry import build as build_registry

    output.mkdir(parents=True, exist_ok=True)
    registry = output / 'registry'
    build_registry(root, clang, registry)
    hooks = output / 'hooks'
    build_hooks(root, hooks, clang)
    toolchain = compiler(root, clang)
    command = [*toolchain, '--no-default-config', '--target=arm64-apple-ios17.4.0', '-O2']
    flags = ['-std=c11', '-ffreestanding', '-nostdinc', '-isystem', str(compiler_include(toolchain)),
             '-isystem', str(headers), '-I' + str(core), '-Wall', '-Wextra', '-Werror']
    programs = []
    for unit in REL_SOURCES:
        ir = output / (unit + '.ll')
        subprocess.run([*command, *flags, '-S', '-emit-llvm', core / (unit + '.c'), '-o', ir], check=True)
        programs.append(ir)
    calls = verify_hook_abis((hooks / (UNIT + '.ll')).read_text(encoding='utf-8'),
                             (output / 'colosseum_rel_entry.ll').read_text(encoding='utf-8'))
    if not shared_disc_reader:
        programs.append(build_fingerprint(core, zstd, output, command, flags))
    objects = []
    for ir in programs:
        obj = ir.with_suffix('.o')
        subprocess.run([*command, '-c', ir, '-o', obj], check=True)
        objects.append(obj)
    objects.extend(registry / (name + '.o') for name in ('function_registry', 'rel_layouts', 'rel_functions'))
    summary = json.loads((registry / 'summary.json').read_bytes())
    meta = json.loads((registry / 'rel_candidates.json').read_bytes())
    return hooks / (UNIT + '.o'), objects, {
        'module_count': len(meta['modules']), 'rel_entries': summary['rel_candidates'],
        'dol_entries': summary['dol_entries'], 'verified_calls': calls,
        'test_roots': list(LINK_ROOTS), 'boot_called': False,
    }

"""GX状態の厳格リンク診断に、固定版の実際のFIFOオブジェクトを追加して依存を特定する。"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess

from audit_colosseum_link import strict_link
from colosseum_renderer_ir import compile_abi_sources
from symbol_bindings import Scalar, Signature, parse_signature
from xd_static_tools import compiler, linker


DATA = '_ZN2gx1gE'
STATE = '%"struct.gx::State"'
FUNCTIONS = {
    '_ZN2gx7writeBPEj': Signature(Scalar('void'), (Scalar('i32'),)),
    '_ZN2gx7writeCPEhj': Signature(Scalar('void'), (Scalar('i8', 'zeroext'), Scalar('i32'))),
    '_ZN2gx7writeXFEtjPKj': Signature(Scalar('void'), (Scalar('i16', 'zeroext'), Scalar('i32'), Scalar('ptr'))),
}
LINK_NAMES = {'_' + name for name in (DATA, *FUNCTIONS)}
STAGE = 'runtime-vi-padsi-os-gxstate'


def unique(pattern, text, description):
    matches = re.findall(pattern, text, re.M)
    if len(matches) != 1:
        raise ValueError('GX FIFOのABIを一意に照合できません: ' + description)
    return matches[0]


def verify_fifo_abi(imports, provider):
    """同じ固定ヘッダーを使って生成した呼出ABIと描画状態の型を確認する。"""
    layout = r'^target datalayout = "([^"]+)"$'
    triple = r'^target triple = "([^"]+)"$'
    state = '^' + re.escape(STATE) + r' = type (.+)$'
    if (unique(triple, imports, 'target triple') != unique(triple, provider, 'target triple') or
            unique(layout, imports, 'target datalayout') != unique(layout, provider, 'target datalayout') or
            unique(state, imports, STATE) != unique(state, provider, STATE)):
        raise ValueError('GXの描画状態型またはターゲットのデータ配置が一致しません')
    declaration = r'^@' + DATA + ' = external global ' + re.escape(STATE) + r', align (\d+)$'
    definition = r'^@' + DATA + ' = global ' + re.escape(STATE) + r' zeroinitializer, align (\d+)$'
    required = int(unique(declaration, imports, DATA))
    provided = int(unique(definition, provider, DATA))
    if provided < required:
        raise ValueError('GXの描画状態のアラインメントを満たしていません')
    for name, expected in FUNCTIONS.items():
        pattern = r'[^\n]*@' + name + r'\([^\n]+'
        want = unique('^declare ' + pattern, imports, name)
        have = unique('^define ' + pattern, provider, name)
        if (re.search(r'\b(?:internal|private|available_externally|weak|linkonce)\w*\b', have.partition('@')[0]) or
                parse_signature(want) != (name, expected) or parse_signature(have) != (name, expected)):
            raise ValueError('GX FIFOの呼出ABIが一致しません: ' + name)
    return {'function_count': len(FUNCTIONS), 'state_required_alignment': required, 'state_provided_alignment': provided}


def baseline_inputs(root, stage):
    source = root / 'build' / ('native-ios-colosseum-link-' + stage)
    baseline = json.loads((root / 'reports' / ('colosseum-static-link-' + stage + '.json')).read_text(encoding='utf-8'))
    manifest = root / 'build/native-ios-colosseum-link-prepared/manifest.json'
    if (baseline['disc_id'] != 'GC6E01' or not baseline.get('gx_state_bindings') or
            baseline['prepared_manifest_sha256'] != hashlib.sha256(manifest.read_bytes()).hexdigest()):
        raise ValueError('GC6E01のGX状態の厳格リンク診断が一致しません')
    args = [json.loads(line) for line in (source / 'all.rsp').read_text(encoding='utf-8').splitlines()]
    prefix = ['-arch', 'arm64', '-platform_version', 'ios', '17.4', '18.5', '-e', '_colo_game_main',
              '-undefined', 'error', '--error-limit=0', '-o', str(source / 'all.macho')]
    if args[:len(prefix)] != prefix:
        raise ValueError('GC6E01のリンク入力の前提が一致しません')
    objects = [Path(arg).resolve() for arg in args[len(prefix):]]
    renderer = source / 'gx-state-providers/gx-state.o'
    if (len(objects) < baseline['compiled_units'] or len(set(objects)) != len(objects) or
            renderer not in objects or any(obj.suffix != '.o' or not obj.is_relative_to(root / 'build') for obj in objects)):
        raise ValueError('GC6E01のリンク済み入力オブジェクトが一致しません')
    return baseline, objects, renderer


def compile_object(clang, ir, obj):
    subprocess.run([*clang, '--no-default-config', '--target=arm64-apple-ios17.4.0', '-O2',
                    '-Wno-override-module', '-ffp-contract=off', '-fno-stack-protector', '-c', ir, '-o', obj], check=True)


def audit(root, headers, cxx_headers, clang=None, link=None, *, stage=STAGE):
    root = root.resolve()
    if not re.fullmatch(r'runtime-[a-z0-9-]+-gxstate', stage):
        raise ValueError('既存GX状態診断の段階を指定してください')
    baseline, objects, renderer = baseline_inputs(root, stage)
    build = root / 'build'
    work = build / ('native-ios-colosseum-link-' + stage + '-fifo')
    work.mkdir(exist_ok=True)
    replay = work / 'baseline'
    replay.mkdir(exist_ok=True)
    toolchain = compiler(root, clang)
    command = linker(root, link)
    target = work / 'gx-state-baseline.o'
    renderer_ir = renderer.with_suffix('.ll')
    compile_object(toolchain, renderer_ir, target)
    if hashlib.sha256(target.read_bytes()).digest() != hashlib.sha256(renderer.read_bytes()).digest():
        raise ValueError('GX状態の元IRから同じオブジェクトを再生成できません')

    port = build / 'native-port-colosseum-pin'
    source = port / 'ext/sms_gx/src/gx_fifo.cpp'
    (_, ir), = compile_abi_sources(Path(__file__).resolve().parents[1], port, work, toolchain,
                                    headers, cxx_headers, (source,))
    matched = verify_fifo_abi(renderer_ir.read_text(encoding='utf-8'), ir.read_text(encoding='utf-8'))
    obj = ir.with_suffix('.o')
    compile_object(toolchain, ir, obj)
    result = {'disc_id': 'GC6E01', 'stage': 'gx_fifo_dependency_diagnostic', 'baseline': stage, 'abi': matched,
              'provider_source': 'ext/sms_gx/src/gx_fifo.cpp'}
    for entry_only, label in ((False, 'all_objects'), (True, 'currently_reachable_from_entry')):
        before = strict_link(command, replay, objects, entry_only)
        if before != baseline[label] or before['duplicate_count']:
            raise ValueError('GX FIFO追加前の厳格リンク診断を再現できません: ' + label)
        after = strict_link(command, work, [*objects, obj], entry_only)
        old, new = (set(report['undefined_symbols']) for report in (before, after))
        if (old - new != LINK_NAMES or after['duplicate_symbols'] != before['duplicate_symbols'] or
                after['direct_entry_dependencies'] != before['direct_entry_dependencies']):
            raise ValueError('GX FIFO以外にも解決したシンボルまたは重複があります: ' + label)
        result[label] = {'before': before['undefined_count'], 'after': after['undefined_count'],
                         'resolved': sorted(old - new), 'exposed': sorted(new - old),
                         'duplicate_count': after['duplicate_count']}
        print(f'{label}: 未解決 {before["undefined_count"]}→{after["undefined_count"]}、重複 {after["duplicate_count"]}')
    report = root / 'reports' / ('colosseum-gx-fifo-dependencies-' + stage + '.json')
    report.write_text(json.dumps(result, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', required=True, type=Path)
    parser.add_argument('--runtime-headers', required=True, type=Path, help='固定のDarwin Cヘッダー')
    parser.add_argument('--cxx-headers', required=True, type=Path, help='固定のlibc++ヘッダー')
    parser.add_argument('--stage', default=STAGE, help='既存のGX状態診断レポートの段階')
    parser.add_argument('--clang', help='Clangのコマンド。例: zig clang')
    parser.add_argument('--linker', help='Mach-O用LLDのコマンド。例: ld64.lld')
    args = parser.parse_args()
    audit(args.root, args.runtime_headers, args.cxx_headers, args.clang, args.linker, stage=args.stage)

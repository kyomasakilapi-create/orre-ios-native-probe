"""原作素材を含まない追加データ検証コードを、静的オブジェクトと登録Cへ変換する。"""
import argparse
import json
from pathlib import Path
import subprocess
import sys
from extra_data import ExtraPool
from rewrite_ios_ir import IOS_TRIPLE, rewrite
from xd_win64_ir import WIN64_TARGET, prepare_wide_converter


def build_probe(clang, port, output, target, native, source=None, unit='extra_probe', allow_variadic=False, registry_name='orre_compiled_extra'):
    port, output, native = map(Path, (port, output, native))
    output.mkdir(parents=True, exist_ok=True)
    def run(command):
        result = subprocess.run(list(map(str, command)), capture_output=True, text=True, encoding='utf-8', errors='replace')
        if result.returncode: raise RuntimeError(result.stdout + result.stderr)
    raw, arm, ios, obj = [output / name for name in ['raw.ll', 'arm.ll', 'ios.ll', 'extra.o']]
    syms = output / 'syms.json'; syms.write_text(json.dumps({'data': {}, 'funcs': {}, 'locals': {}}), encoding='utf-8')
    run([clang, '--no-default-config', '--target=x86_64-linux-gnux32', '-ffreestanding', '-fno-builtin', '-fno-pic',
         '-O0', '-Xclang', '-disable-O0-optnone', '-S', '-emit-llvm', source or native / 'probes/extra_probe.c', '-o', raw])
    converter = port / 'tools/befix.py'
    if target == WIN64_TARGET:
        converter_text = prepare_wide_converter(converter.read_text(encoding='utf-8'))
        converter = output / 'befix-win64.py'
        converter.write_text(converter_text, encoding='utf-8')
    run([sys.executable, '-X', 'utf8', '-I', converter, raw, arm, '--unit', unit, '--syms', syms, '--arm64'])
    pool = ExtraPool(); pool.collect(unit, arm.read_text(encoding='utf-8'), {}); pool.finalize()
    text, addresses, aliases = pool.prepare(unit)
    # 自作試験専用の関数表で検証し、既存ゲーム実装のcolo_fnと混在させない。
    text = text.replace('@colo_fn(', '@orre_extra_probe_fn(')
    ios.write_text(rewrite(text, addresses, allow_dispatch=True, allow_extra=True, function_aliases=aliases,
                           allow_variadic=allow_variadic, target=WIN64_TARGET if target == WIN64_TARGET else IOS_TRIPLE), encoding='utf-8', newline='\n')
    run([clang, '--no-default-config', '--target=' + target, '-O2', '-Wno-override-module', '-c', ios, '-o', obj])
    registry_text = pool.registry_c()
    if registry_name != 'orre_compiled_extra':
        # 一つの実行ファイルへ複数の自作試験用イメージをリンクするための名前空間。
        import re
        if not re.fullmatch(r'orre_[a-z0-9_]+', registry_name): raise ValueError('登録表の識別子が不正です')
        registry_text = registry_text.replace('orre_compiled_extra', registry_name)
        registry_text = registry_text.replace('orre_extra_functions', registry_name + '_functions')
        registry_text = registry_text.replace('orre_extra_ctors', registry_name + '_ctors')
    registry = output / 'registry.c'; registry.write_text(registry_text, encoding='utf-8', newline='\n')
    return obj, registry, pool


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ['clang', 'port', 'output', 'target', 'native']: parser.add_argument('--' + name, required=True)
    group = parser.add_mutually_exclusive_group()
    group.add_argument('--variadic-probe', action='store_true')
    group.add_argument('--runtime-probe', action='store_true')
    group.add_argument('--thread-probe', action='store_true')
    group.add_argument('--os-threads-probe', action='store_true')
    group.add_argument('--idle-probe', action='store_true')
    group.add_argument('--video-probe', action='store_true')
    group.add_argument('--gx-copy-probe', action='store_true')
    group.add_argument('--gx-geometry-probe', action='store_true')
    args = parser.parse_args()
    if args.gx_geometry_probe:
        build_probe(args.clang, args.port, args.output, args.target, args.native,
                    Path(args.native) / 'probes/gx_geometry_probe.c', 'gx_geometry_probe', False, 'orre_geometry_extra')
    elif args.gx_copy_probe:
        build_probe(args.clang, args.port, args.output, args.target, args.native,
                    Path(args.native) / 'probes/gx_copy_probe.c', 'gx_copy_probe', False, 'orre_gx_extra')
    elif args.video_probe:
        build_probe(args.clang, args.port, args.output, args.target, args.native,
                    Path(args.native) / 'probes/video_probe.c', 'video_probe', False, 'orre_video_extra')
    elif args.idle_probe:
        build_probe(args.clang, args.port, args.output, args.target, args.native,
                    Path(args.native) / 'probes/idle_probe.c', 'idle_probe', False, 'orre_idle_extra')
    elif args.os_threads_probe:
        build_probe(args.clang, args.port, args.output, args.target, args.native,
                    Path(args.native) / 'probes/os_threads_probe.c', 'os_threads_probe', False, 'orre_threads_extra')
    elif args.thread_probe:
        build_probe(args.clang, args.port, args.output, args.target, args.native,
                    Path(args.native) / 'probes/thread_probe.c', 'thread_probe', False, 'orre_thread_extra')
    elif args.runtime_probe:
        build_probe(args.clang, args.port, args.output, args.target, args.native,
                    Path(args.native) / 'probes/runtime_probe.c', 'runtime_probe', False, 'orre_runtime_extra')
    elif args.variadic_probe:
        build_probe(args.clang, args.port, args.output, args.target, args.native,
                    Path(args.native) / 'probes/variadic_probe.c', 'variadic_probe', True, 'orre_variadic_extra')
    else:
        build_probe(args.clang, args.port, args.output, args.target, args.native)

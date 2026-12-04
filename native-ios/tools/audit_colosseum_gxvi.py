"""GC6E01の初期GX・VI呼び出しを、固定の既存実装が生成するApple ARM64 IRと照合する。"""
import argparse
from collections import Counter, defaultdict
import hashlib
import json
from pathlib import Path
import re
import subprocess

from audit_colosseum_link import prepared_objects
from static_source_plan import source_plan
from symbol_bindings import parse_signature
from xd_static_tools import compiler, compiler_include


SEMANTIC_CHECKS = {
    'GXInit': 'タイトル固有の初期FIFO記述子を必要とする',
    'GXLoadNrmMtxImm': 'ゲストの32ビットアドレスとビッグエンディアン行列を接続する',
    'GXLoadPosMtxImm': 'ゲストの32ビットアドレスとビッグエンディアン行列を接続する',
    'GXSetProjection': 'ビッグエンディアン行列を読む既存アダプター経由で接続する',
    'GXSetDrawSyncCallback': 'ゲストのコールバックIDをホスト関数表で解決する',
    'GXSetDrawDoneCallback': 'ゲストのコールバックIDをホスト関数表で解決する',
    'GXPixModeSync': '描画側の本体は空。描画順序の契約を確認する',
    'GXSetCopyClear': 'RGBA構造体の受渡しとゲストの色順を確認する',
    'GXInitLightColor': 'RGBA構造体の受渡しとゲストの色順を確認する',
}
NAME = re.compile(r'@((?:orre_xd_|orre_sms_)?(?:GX|VI)[-\w]+)\(')


def shape(signature):
    return (signature.result.llvm() + '(' + ', '.join(arg.argument() for arg in signature.arguments) + ')'
            if signature else 'unsupported')


def collect_imports(names, modules):
    patterns = re.compile(r'@(' + '|'.join(sorted(names)) + r')(?![-\w.$])')
    observed = defaultdict(lambda: defaultdict(set))
    for unit, text in modules:
        for line in text.splitlines():
            for match in patterns.finditer(line):
                name = match[1]
                signature = None
                if line[match.end():].startswith('(') and (line.startswith('declare ') or
                                                           re.search(r'\bcall\b', line[:match.start()])):
                    try:
                        called, candidate = parse_signature(line)
                        if called == name:
                            signature = candidate
                    except ValueError:
                        pass
                observed[name][shape(signature)].add(unit)
    return observed


def providers(names, native, port, output, clang, headers, cxx_headers):
    pin = json.loads((native.parent / 'cloud/dependencies.lock.json').read_text(encoding='utf-8'))
    expected = next(row for row in pin['repositories'] if row['path'] == 'repos/pokemon-colosseum')
    verified = subprocess.check_output(['git', '-C', port, 'rev-parse', 'HEAD', 'HEAD^{tree}'], text=True).splitlines()
    if verified != [expected['commit'], expected['tree']]:
        raise ValueError('GC6E01の描画提供元の固定版が一致しません')
    subprocess.run(['git', '-C', port, 'diff', '--quiet', 'HEAD', '--', 'ext/sms_gx', 'ext/port_headers', 'ext/dolphin_sdk'], check=True)
    core, renderer, ext = native / 'core', native / 'renderer-check', port / 'ext'
    sources = (core / 'video.c', renderer / 'xd_gx_matrices.cpp', renderer / 'xd_fifo_sdk.cpp',
               ext / 'sms_gx/src/gx_api.cpp')
    common = [*clang, '--no-default-config', '--target=arm64-apple-ios17.4.0', '-O2', '-ffreestanding', '-nostdinc',
              '-DORRE_RUNTIME_BUILD=1', '-I' + str(core)]
    sdk = ['-I' + str(ext / part) for part in ('sms_gx/src', 'sms_gx/port_include', 'port_headers/port_include',
                                              'dolphin_sdk/include', 'sms_gx/include', 'port_headers')]
    exports = {}
    for source in sources:
        flags = ['-std=c11']
        if source.suffix == '.cpp':
            flags = ['-x', 'c++', '-std=c++17', '-isystem', str(cxx_headers),
                     '-D_LIBCPP_HARDENING_MODE_DEFAULT=_LIBCPP_HARDENING_MODE_NONE', '-I' + str(renderer),
                     *sdk, '-include', str(renderer / 'renderer_namespace.h')]
        ir = output / (source.stem + '.ll')
        subprocess.run([*common, *flags, '-isystem', str(compiler_include(clang)), '-isystem', str(headers),
                        '-S', '-emit-llvm', source, '-o', ir], check=True)
        for line in ir.read_text(encoding='utf-8').splitlines():
            matched = NAME.search(line) if line.startswith('define ') else None
            if matched:
                name = matched[1].removeprefix('orre_xd_').removeprefix('orre_sms_')
                if name not in names:
                    continue
                symbol, signature = parse_signature(line)
                # ビッグエンディアン行列やFIFO用の既存アダプターを先に評価する。
                exports.setdefault(name, (source.name, symbol, shape(signature)))
    return exports


def audit(root, headers, cxx_headers, clang=None):
    root = root.resolve()
    build = root / 'build'
    port = build / 'native-port-colosseum-pin'
    baseline = json.loads((root / 'reports/colosseum-static-link-runtime.json').read_text(encoding='utf-8'))
    manifest = (build / 'native-ios-colosseum-link-prepared/manifest.json').read_bytes()
    if (baseline['disc_id'] != 'GC6E01' or not baseline['shared_runtime'] or
            baseline['prepared_manifest_sha256'] != hashlib.sha256(manifest).hexdigest()):
        raise ValueError('共有ランタイムまでのGC6E01厳格リンク診断が一致しません')
    names = {name[1:] for name in baseline['currently_reachable_from_entry']['undefined_symbols']
             if name.startswith(('_GX', '_VI'))}
    if (sum(name.startswith('GX') for name in names), sum(name.startswith('VI') for name in names)) != (39, 9):
        raise ValueError('固定版GC6E01の起動時のGX・VI対象件数と一致しません')
    units = [row['unit'] for row in source_plan(port / 'build')]
    objects = prepared_objects(root, units)
    hashes = {row['単位']: row['生成IRのSHA256'] for row in json.loads(manifest)['単位別']}

    def modules():
        for unit, path in zip(units, objects, strict=True):
            data = path.with_suffix('.ll').read_bytes()
            if hashlib.sha256(data).hexdigest() != hashes[unit]:
                raise ValueError('GX・VI呼び出しIRのハッシュが一致しません: ' + unit)
            yield unit, data.decode('utf-8')

    observed = collect_imports(names, modules())
    output = build / 'native-ios-colosseum-gxvi-abi'
    output.mkdir(exist_ok=True)
    exports = providers(names, Path(__file__).resolve().parents[1], port, output, compiler(root, clang), headers, cxx_headers)
    if exports.keys() != names or observed.keys() != names:
        raise ValueError('起動時のGX・VI呼び出しまたは提供元が不足しています')
    results, totals = {}, Counter()
    for name in sorted(names):
        source, symbol, provider_abi = exports[name]
        observed_abis = {signature: sorted(units) for signature, units in sorted(observed[name].items())}
        exact = observed_abis.keys() == {provider_abi}
        totals[(name[:2], 'exact' if exact else 'mismatch')] += 1
        results[name] = {'provider': source, 'symbol': symbol, 'provider_abi': provider_abi,
                         'observed_abis': observed_abis, 'exact_abi': exact,
                         'runtime_check': SEMANTIC_CHECKS.get(name)}
    summary = {family: {kind: totals[family, kind] for kind in ('exact', 'mismatch')} for family in ('GX', 'VI')}
    result = {'disc_id': 'GC6E01', 'stage': 'provider_abi_comparison', 'summary': summary, 'symbols': results}
    (root / 'reports/colosseum-gxvi-abi.json').write_text(json.dumps(result, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(json.dumps(summary, ensure_ascii=False))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', required=True, type=Path)
    parser.add_argument('--runtime-headers', required=True, type=Path, help='固定のDarwin Cヘッダー')
    parser.add_argument('--cxx-headers', required=True, type=Path, help='固定のlibc++ヘッダー')
    parser.add_argument('--clang', help='Clangのコマンド。例: zig clang')
    args = parser.parse_args()
    audit(args.root, args.runtime_headers, args.cxx_headers, args.clang)

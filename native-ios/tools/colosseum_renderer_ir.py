"""GC6E01の描画ABI調査用に、公開固定ソースのApple ARM64 IRを生成する。"""
import json
import subprocess

from xd_static_tools import compiler_include


def compile_abi_sources(native, port, output, clang, headers, cxx_headers, sources):
    pin = json.loads((native.parent / 'cloud/dependencies.lock.json').read_text(encoding='utf-8'))
    expected = next(row for row in pin['repositories'] if row['path'] == 'repos/pokemon-colosseum')
    verified = subprocess.check_output(['git', '-C', port, 'rev-parse', 'HEAD', 'HEAD^{tree}'], text=True).splitlines()
    if verified != [expected['commit'], expected['tree']]:
        raise ValueError('GC6E01の描画提供元の固定版が一致しません')
    subprocess.run(['git', '-C', port, 'diff', '--quiet', 'HEAD', '--', 'ext/sms_gx', 'ext/port_headers', 'ext/dolphin_sdk'], check=True)
    core, renderer, ext = native / 'core', native / 'renderer-check', port / 'ext'
    common = [*clang, '--no-default-config', '--target=arm64-apple-ios17.4.0', '-O2', '-ffreestanding', '-nostdinc',
              '-DORRE_RUNTIME_BUILD=1', '-I' + str(core)]
    sdk = ['-I' + str(ext / part) for part in ('sms_gx/src', 'sms_gx/port_include', 'port_headers/port_include',
                                              'dolphin_sdk/include', 'sms_gx/include', 'port_headers')]
    include = compiler_include(clang)
    for source in sources:
        flags = ['-std=c11']
        if source.suffix == '.cpp':
            flags = ['-x', 'c++', '-std=c++17', '-isystem', str(cxx_headers),
                     '-D_LIBCPP_HARDENING_MODE_DEFAULT=_LIBCPP_HARDENING_MODE_NONE', '-I' + str(renderer),
                     *sdk, '-include', str(renderer / 'renderer_namespace.h')]
        ir = output / (source.stem + '.ll')
        subprocess.run([*common, *flags, '-isystem', str(include), '-isystem', str(headers),
                        '-S', '-emit-llvm', source, '-o', ir], check=True)
        yield source, ir

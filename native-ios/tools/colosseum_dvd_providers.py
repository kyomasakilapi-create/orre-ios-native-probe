"""固定版のDVDInitを、実ディスクを登録して使う共有DVDサービスへ接続する。"""
import hashlib
import json
from pathlib import Path
import re
import subprocess

from symbol_bindings import Scalar, Signature, parse_signature
from xd_battle_rules import check_selected_rules, select_rules


DVD_INIT = 'DVDInit'
DVD_INIT_ABI = Signature(Scalar('void'), ())
DVD_INIT_CALLERS = frozenset(('hsd_initialize', 'game_gs_dvd_r47_prefix', 'game_wazaViewer_exact_801D56B0'))
DVD_ROOTS = ('orre_dvd_bind', 'orre_dvd_shutdown')
DVD_EXPORTS = {DVD_INIT, *DVD_ROOTS, 'orre_dvd_unbind'}
DVD_IMPORTS = {
    'abort', 'free', 'memcmp', 'bcmp', 'memset', 'orre_disc_reader_inspect',
    'orre_runtime_active', 'orre_runtime_remove_events', 'orre_guest_pointer',
    'orre_write_be32', 'orre_dispatch_lookup',
}
DVD_REFERENCE = re.compile(r'@DVDInit\b(?![-\w.$])')


def verify_dvd_init_calls(units):
    seen = {}
    for unit, (path, sha256) in units.items():
        source = path.read_bytes()
        if b'@DVDInit' not in source:
            continue
        if hashlib.sha256(source).hexdigest() != sha256:
            raise ValueError(f'{unit}: DVDInitのIRハッシュが一致しません')
        declarations, calls = 0, 0
        for line in source.decode('utf-8').splitlines():
            match = DVD_REFERENCE.search(line)
            if not match:
                continue
            if parse_signature(line) != (DVD_INIT, DVD_INIT_ABI):
                raise ValueError(f'{unit}: DVDInitのABIが一致しません')
            if line.startswith('declare '):
                declarations += 1
            elif re.search(r'\bcall\s+void\s+$', line[:match.start()]):
                calls += 1
            else:
                raise ValueError(f'{unit}: DVDInitの参照形式が一致しません')
        if declarations or calls:
            if (declarations, calls) != (1, 1):
                raise ValueError(f'{unit}: DVDInitの宣言または呼出し数が一致しません')
            seen[unit] = calls
    if seen.keys() != DVD_INIT_CALLERS:
        raise ValueError('DVDInitの固定版の呼出元が一致しません')
    return seen


def pinned_zstd_sources(zstd):
    pins = json.loads(Path(__file__).with_name('zstd-pins.json').read_bytes())['files']
    sources = []
    for name, sha256 in sorted(pins.items()):
        if not name.startswith('lib/'):
            continue
        path = (zstd / name).resolve()
        if not path.is_relative_to(zstd) or hashlib.sha256(path.read_bytes()).hexdigest() != sha256:
            raise ValueError('DVDのZstandard依存が固定版と一致しません: ' + name)
        if path.suffix == '.c':
            sources.append(path)
    return sources


def build_dvd_init_provider(core, output, compiler):
    # このリンク診断はDVDInitに限定する。未照合のSDK関数を同名だけで接続しない。
    provider = output / 'dvd-init.ll'
    checked = output / 'dvd-init-selected.ll'
    built = output / 'dvd-init.o'
    command = [*compiler, '-O2', '-std=c11', '-Wall', '-Wextra', '-Werror']
    subprocess.run([*command, '-S', '-emit-llvm', core / 'dvd_services.c', '-o', provider], check=True)
    checked.write_text(select_rules(provider.read_text(encoding='utf-8'), DVD_EXPORTS), encoding='utf-8')
    optimized = subprocess.check_output([*compiler, '-O2', '-x', 'ir', '-S', '-emit-llvm', checked, '-o', '-'],
                                        text=True)
    check_selected_rules(optimized, DVD_EXPORTS, DVD_IMPORTS)
    definitions = [parse_signature(line) for line in optimized.splitlines()
                   if line.startswith('define ') and DVD_REFERENCE.search(line)]
    if definitions != [(DVD_INIT, DVD_INIT_ABI)]:
        raise ValueError('共有DVDInitのABIが一致しません')
    checked.write_text(optimized, encoding='utf-8')
    subprocess.run([*compiler, '-O2', '-x', 'ir', '-c', checked, '-o', built], check=True)
    return built


APPLE_IOS_CLANG = ('xcrun', '--sdk', 'iphoneos', 'clang', '-arch', 'arm64', '-mios-version-min=17.4')


def build_dvd_providers(units, core, output, zstd, *, compiler=APPLE_IOS_CLANG):
    calls = verify_dvd_init_calls(units)
    sources = pinned_zstd_sources(zstd.resolve())
    output.mkdir(exist_ok=True)
    objects = [build_dvd_init_provider(core, output, compiler)]
    common = [*compiler, '-O2', '-std=c11', '-DZSTD_DISABLE_ASM', '-DZSTD_LEGACY_SUPPORT=0',
              '-I', zstd / 'lib']
    for source in [*sources, core / 'disc_reader.c']:
        obj = output / (source.stem + '.o')
        flags = ['-Wall', '-Wextra', '-Werror', '-Wno-deprecated-declarations'] if source.stem == 'disc_reader' else []
        subprocess.run([*common, *flags, '-c', source, '-o', obj], check=True)
        objects.append(obj)
    return objects, {'verified_calls': calls, 'test_roots': list(DVD_ROOTS),
                     'scope': 'strict_link_diagnostic', 'boot_called': False}

"""固定版のDVD初期化とファイル参照を共有DVDサービスへ接続する。"""
import hashlib
from itertools import count
import json
from pathlib import Path
import re
import subprocess

from extra_data import replace_symbols
from symbol_bindings import Scalar, Signature, parse_signature
from xd_battle_rules import check_selected_rules, select_rules


DVD_INIT = 'DVDInit'
DVD_INIT_ABI = Signature(Scalar('void'), ())
DVD_INIT_CALLERS = frozenset(('hsd_initialize', 'game_gs_dvd_r47_prefix', 'game_wazaViewer_exact_801D56B0'))
I32 = Scalar('i32')
PTR = Scalar('ptr')
DVD_FILE_ABI = {
    'DVDConvertPathToEntrynum': Signature(I32, (PTR,)),
    'DVDOpen': Signature(I32, (PTR, PTR)),
    'DVDGetCurrentDiskID': Signature(PTR, ()),
    'DVDGetCommandBlockStatus': Signature(I32, (PTR,)),
    'DVDClose': Signature(I32, (PTR,)),
    'DVDCancel': Signature(I32, (PTR,)),
    'DVDRead': Signature(I32, (PTR, PTR, I32, I32, I32)),
    'DVDReadAsync': Signature(I32, (PTR, PTR, I32, I32, PTR, I32)),
    'DVDSeekAsyncPrio': Signature(I32, (PTR, I32, PTR, I32)),
    'DVDGetDriveStatus': Signature(I32, ()),
    'DVDSetAutoFatalMessaging': Signature(Scalar('void'), (I32,)),
}
DVD_FILE_CALLERS = {
    'DVDConvertPathToEntrynum': {'game_gs_dvd_candidate_80167E64': 1},
    'DVDOpen': {'dolphin_thp_THPPlayer': 1, 'game_gs_dvd_candidate_80167E64': 1,
                'game_menu_menu_candidate_80073E8C_gc20': 2, 'game_menu_menu_candidate_r47_80079C1C': 2},
    'DVDGetCurrentDiskID': {'game_fsys_fsys_system_8017AAA4': 1, 'game_gs_dvd_r47_prefix': 1,
                            'game_menu_menu_candidate_80073E8C_gc20': 1, 'game_menu_menu_candidate_r47_80079C1C': 1},
    'DVDGetCommandBlockStatus': {'game_gs_dvd_candidate_80167040': 1},
    'DVDClose': {'dolphin_thp_THPPlayer': 7, 'game_gs_dvd_candidate_80167E64': 1,
                 'game_menu_menu_candidate_80073E8C_gc20': 2, 'game_menu_menu_candidate_r47_80079C1C': 2},
    'DVDCancel': {'dolphin_thp_THPPlayer': 1},
    'DVDRead': {'dolphin_thp_THPPlayer': 6, 'dolphin_thp_THPRead': 1, 'game_gs_dvd_candidate_80167E64': 1,
                'game_menu_menu_candidate_80073E8C_gc20': 2, 'game_menu_menu_candidate_r47_80079C1C': 1},
    'DVDReadAsync': {'game_gs_dvd_candidate_80167E64': 1},
    'DVDSeekAsyncPrio': {'game_gs_dvd_candidate_80167040': 1},
    'DVDGetDriveStatus': {'game_gs_dvd_candidate_80167040': 1},
    'DVDSetAutoFatalMessaging': {'game_gs_dvd_r47_prefix': 1},
}
DVD_ABI = {DVD_INIT: DVD_INIT_ABI, **DVD_FILE_ABI}
DVD_CALLERS = {DVD_INIT: dict.fromkeys(DVD_INIT_CALLERS, 1), **DVD_FILE_CALLERS}
VOID_CLOSE_UNITS = DVD_FILE_CALLERS['DVDClose'].keys() - {'dolphin_thp_THPPlayer'}
VOID_CLOSE_DECLARE = re.compile(r'^(declare (?:dso_local )?)void (?=@DVDClose\()', re.M)
VOID_CLOSE_CALL = re.compile(r'^( +)((?:(?:tail|notail) )?call )void (?=@DVDClose\()', re.M)
AUTO_FATAL_UNIT = 'game_gs_dvd_r47_prefix'
AUTO_FATAL_CALL = re.compile(r'^( +)(%[A-Za-z_.][-\w.]*) = call i32 (@DVDSetAutoFatalMessaging\(i32 noundef 1\) #\d+)$', re.M)
AUTO_FATAL_DECLARATION = re.compile(r'^(declare (?:dso_local )?)i32 (?=@DVDSetAutoFatalMessaging\()', re.M)

DVD_ROOTS = ('orre_dvd_bind', 'orre_dvd_shutdown')
DVD_EXPORTS = {*DVD_ABI, *DVD_ROOTS, 'orre_dvd_unbind'}
DVD_IMPORTS = {
    'abort', 'free', 'memcmp', 'bcmp', 'memset', '__memcpy_chk', '__memset_chk', 'orre_disc_reader_inspect',
    'orre_runtime_active', 'orre_runtime_remove_events', 'orre_runtime_enqueue_completion',
    'orre_guest_pointer', 'orre_guest_logical',
    'orre_write_be32', 'orre_dispatch_lookup',
    'orre_disc_reader_entry', 'orre_disc_reader_find', 'orre_guest_checked',
    'orre_guest_string', 'orre_read_be32', 'orre_runtime_poll', 'orre_disc_reader_read',
    'orre_runtime_work_begin', 'orre_runtime_work_end', 'orre_gc6e01_boot_trace', 'snprintf', '__snprintf_chk',
    'OSDisableInterrupts', 'OSRestoreInterrupts',
}


def normalize_dvd_close(units, output, compiler):
    replacements = {}
    for unit in sorted(VOID_CLOSE_UNITS):
        original, digest = units[unit]
        source = original.read_bytes()
        if hashlib.sha256(source).hexdigest() != digest:
            raise ValueError('固定版のDVDクローズ呼出元が一致しません: ' + unit)
        # Name the discarded results so they do not consume an LLVM unnamed value number.
        text = source.decode('utf-8')
        if '%orre.dvd.close.' in text:
            raise ValueError('DVDクローズの一時変数名が固定版と重複しています: ' + unit)
        text, declarations = VOID_CLOSE_DECLARE.subn(r'\g<1>i32 ', text)
        indices = count()
        text, calls = VOID_CLOSE_CALL.subn(
            lambda match: f'{match[1]}%orre.dvd.close.{next(indices)} = {match[2]}i32 ', text)
        if declarations != 1 or calls != DVD_FILE_CALLERS['DVDClose'][unit]:
            raise ValueError('固定版の戻り値なしDVDCloseの呼出し数が一致しません: ' + unit)
        path = output / (unit + '.ll')
        path.write_text(text, encoding='utf-8')
        obj = path.with_suffix('.o')
        subprocess.run([*compiler, '-O2', '-Wno-override-module', '-c', path, '-o', obj], check=True)
        replacements[unit] = obj
    return replacements


def normalize_auto_fatal_call(text):
    functions = list(re.finditer(r'^define [^\n]*@GSdvdInit\([^\n]*\n(.*?)(?=^\})', text, re.M | re.S))
    if len(functions) != 1:
        raise ValueError('固定版のGSdvdInitを一意に確認できません')
    init = functions[0]
    body = init[1]
    calls = list(AUTO_FATAL_CALL.finditer(body))
    if len(calls) != 1 or len(re.findall(re.escape(calls[0][2]) + r'(?![-\w.])', body)) != 1:
        raise ValueError('固定版でDVD自動エラー表示の戻り値が使われるか、呼出し数が一致しません')
    body = AUTO_FATAL_CALL.sub(r'\g<1>call void \g<3>', body)
    text = text[:init.start(1)] + body + text[init.end(1):]
    text, declarations = AUTO_FATAL_DECLARATION.subn(r'\g<1>void ', text)
    if declarations != 1:
        raise ValueError('固定版のDVD自動エラー表示の宣言が一致しません')
    return text


def normalize_dvd_auto_fatal(units, output, compiler):
    path, digest = units[AUTO_FATAL_UNIT]
    source = path.read_bytes()
    if hashlib.sha256(source).hexdigest() != digest:
        raise ValueError('固定版のDVD自動エラー表示の呼出元IRが一致しません')
    ir = output / (AUTO_FATAL_UNIT + '.ll')
    ir.write_text(normalize_auto_fatal_call(source.decode('utf-8')), encoding='utf-8')
    obj = ir.with_suffix('.o')
    subprocess.run([*compiler, '-O2', '-Wno-override-module', '-c', ir, '-o', obj], check=True)
    return {AUTO_FATAL_UNIT: obj}


def verify_dvd_calls(units, signatures=DVD_ABI, expected=DVD_CALLERS):
    reference = re.compile(r'@"?(' + '|'.join(signatures) + r')"?(?![-\w.$])')
    needles = tuple(name.encode() for name in signatures)
    seen = {name: {} for name in signatures}
    for unit, (path, sha256) in units.items():
        source = path.read_bytes()
        if not any(needle in source for needle in needles):
            continue
        if hashlib.sha256(source).hexdigest() != sha256:
            raise ValueError(f'{unit} のDVD参照のIRハッシュが一致しません')
        declarations, calls = {}, {}
        for line in source.decode('utf-8').splitlines():
            matches = list(reference.finditer(line))
            if not matches:
                continue
            if len(matches) != 1:
                raise ValueError(f'{unit} のDVD関数の参照を一意に照合できません')
            match = matches[0]
            name = match[1]
            if parse_signature(line) != (name, signatures[name]):
                raise ValueError(f'{unit} の{name}のABIが一致しません')
            if line.startswith('declare '):
                declarations[name] = declarations.get(name, 0) + 1
            elif re.search(r'\bcall\b', line[:match.start()]):
                calls[name] = calls.get(name, 0) + 1
            else:
                raise ValueError(f'{unit} の{name}の参照形式が一致しません')
        for name in declarations.keys() | calls.keys():
            if declarations.get(name) != 1 or calls.get(name) != expected[name].get(unit, 1):
                raise ValueError(f'{unit} の{name}の宣言または呼出し数が一致しません')
            seen[name][unit] = calls[name]
    for name, locations in seen.items():
        if locations != expected[name]:
            raise ValueError(f'{name}の固定版の呼出元が一致しません')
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


def build_selected_dvd_provider(core, output, compiler):
    # 固定版の呼び出しと署名を照合した公開関数と、セッション所有に必要な関数を残す。
    provider = output / 'dvd-init.ll'
    checked = output / 'dvd-init-selected.ll'
    built = output / 'dvd-init.o'
    command = [*compiler, '-O2', '-std=c11', '-Wall', '-Wextra', '-Werror', '-DORRE_GC6E01_COMPLETIONS']
    subprocess.run([*command, '-S', '-emit-llvm', core / 'dvd_services.c', '-o', provider], check=True)
    source = replace_symbols(provider.read_text(encoding='utf-8'), {
        'DVDReadPrio': 'DVDRead', 'DVDReadAsyncPrio': 'DVDReadAsync',
    })
    checked.write_text(select_rules(source, DVD_EXPORTS), encoding='utf-8')
    optimized = subprocess.check_output([*compiler, '-O2', '-x', 'ir', '-S', '-emit-llvm', checked, '-o', '-'],
                                        text=True)
    check_selected_rules(optimized, DVD_EXPORTS, DVD_IMPORTS)
    definitions = {}
    for line in optimized.splitlines():
        if line.startswith('define ') and any(f'@{name}(' in line for name in DVD_ABI):
            name, signature = parse_signature(line)
            definitions[name] = signature
    if definitions != DVD_ABI:
        raise ValueError('共有DVDの公開関数のABIが一致しません')
    checked.write_text(optimized, encoding='utf-8')
    subprocess.run([*compiler, '-O2', '-x', 'ir', '-c', checked, '-o', built], check=True)
    return built


APPLE_IOS_CLANG = ('xcrun', '--sdk', 'iphoneos', 'clang', '-arch', 'arm64', '-mios-version-min=17.4')


def build_dvd_providers(units, core, output, zstd, *, compiler=APPLE_IOS_CLANG):
    output.mkdir(exist_ok=True)
    replacements = {**normalize_dvd_close(units, output, compiler), **normalize_dvd_auto_fatal(units, output, compiler)}
    checked_units = dict(units)
    for unit, obj in replacements.items():
        path = obj.with_suffix('.ll')
        checked_units[unit] = (path, hashlib.sha256(path.read_bytes()).hexdigest())
    calls = verify_dvd_calls(checked_units)
    sources = pinned_zstd_sources(zstd.resolve())
    objects = [build_selected_dvd_provider(core, output, compiler)]
    common = [*compiler, '-O2', '-std=c11', '-DZSTD_DISABLE_ASM', '-DZSTD_LEGACY_SUPPORT=0',
              '-I', zstd / 'lib']
    for source in [*sources, core / 'disc_reader.c']:
        obj = output / (source.stem + '.o')
        flags = ['-Wall', '-Wextra', '-Werror', '-Wno-deprecated-declarations'] if source.stem == 'disc_reader' else []
        subprocess.run([*common, *flags, '-c', source, '-o', obj], check=True)
        objects.append(obj)
    return replacements, objects, {'verified_calls': calls[DVD_INIT],
                     'verified_file_calls': {name: calls[name] for name in DVD_FILE_ABI}, 'test_roots': list(DVD_ROOTS),
                     'scope': 'strict_link_diagnostic', 'boot_called': False}

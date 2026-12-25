"""GC6E01のログとキャッシュ反映を、型を照合した共有実装に接続する。"""
import hashlib
import re
import subprocess

from colosseum_renderer_ir import compile_abi_sources
from function_providers import NAME
from symbol_bindings import Scalar, Signature, parse_signature


LOGS = frozenset(('OSReport', 'colo_log'))
FLUSH = 'DCFlushRange'
CACHE_OPERATIONS = (FLUSH, 'DCFlushRangeNoSync', 'DCStoreRange', 'DCStoreRangeNoSync', 'DCInvalidateRange')
SYMBOLS = ('OSReport', *CACHE_OPERATIONS, 'colo_log')
POINTER_TRAP = 'port_ptr32_trap'
PROVIDERS = (*SYMBOLS, POINTER_TRAP)
REFERENCE = re.compile(r'@"?(' + '|'.join(SYMBOLS) + r')"?(?![-\w.$])')
FLUSH_ABI = Signature(Scalar('void'), (Scalar('ptr'), Scalar('i32')))
PROVIDER_ABI = {**dict.fromkeys(CACHE_OPERATIONS, FLUSH_ABI), POINTER_TRAP: Signature(Scalar('void'), (Scalar('ptr'),))}
LEGACY_UNIT = 'game_field_candidate_801195AC'
LEGACY_DECLARATION = re.compile(r'^declare (?:dso_local )?void @DCFlushRange\(\.\.\.\)(?: #\d+)?$')
LOG_PARAMETERS = re.compile(r'^@(?:OSReport|colo_log)\(ptr(?: noundef)?(?: %[-\w.$]+)?, \.\.\.\)')
VARIADIC_SCALARS = frozenset({'ptr', 'i32', 'i64', 'double'})
CALL = r'\s*(?:(?:tail|notail) )?call void'
LOCAL = re.compile(r'\b(?:internal|private)\b')
UNSUPPORTED_LINKAGE = re.compile(r'\b(?:available_externally|weak\w*|linkonce\w*|hidden|protected|comdat|dllexport|dllimport)\b')
LOCAL_OR_IMPORTED_GLOBAL = re.compile(r'^@(?:"[^"\n]+"|[-\w.$]+) = (?:internal|private|external)\b')


def verify_imports(unit, text):
    counts = dict.fromkeys(SYMBOLS, 0)
    old_declaration = 0
    old_call = 0
    output = []
    references = 0
    for line in text.splitlines(keepends=True):
        matches = list(REFERENCE.finditer(line))
        if not matches:
            output.append(line)
            continue
        if len(matches) != 1:
            raise ValueError(f'{unit}: ログ・キャッシュの呼出先を一意に確認できません')
        match, = matches
        name, prefix = match[1], line[:match.start()]
        if not line[match.end():].startswith('(') or line[match.start():match.end()] != '@' + name:
            raise ValueError(f'{unit}: ログ・キャッシュの参照形式が一致しません: {name}')
        references += 1
        if prefix in ('declare void ', 'declare dso_local void '):
            if name in LOGS:
                if not LOG_PARAMETERS.match(line[match.start():]):
                    raise ValueError(f'{unit}: {name}の可変引数宣言が一致しません')
            elif LEGACY_DECLARATION.fullmatch(line.rstrip('\n')):
                old_declaration += 1
                # この単位の呼出命令に明示された固定引数型を宣言にも使う。
                line = line.replace('@DCFlushRange(...)', '@DCFlushRange(ptr, i32)', 1)
            elif parse_signature(line) != (name, FLUSH_ABI):
                raise ValueError(f'{unit}: {name}の宣言とABIが一致しません')
        elif name in LOGS and re.fullmatch(CALL + r' \(ptr, \.\.\.\) ', prefix):
            _, call = parse_signature('call void ' + line[match.start():])
            if (not call.arguments or call.arguments[0] != Scalar('ptr') or
                    any(arg.kind not in VARIADIC_SCALARS or arg.extension for arg in call.arguments[1:])):
                raise ValueError(f'{unit}: {name}の可変引数型が一致しません')
            counts[name] += 1
        elif name in CACHE_OPERATIONS and re.fullmatch(CALL + r'(?: \(ptr, i32\))? ', prefix):
            if parse_signature('call void ' + line[match.start():]) != (name, FLUSH_ABI):
                raise ValueError(f'{unit}: {name}の呼出ABIが一致しません')
            old_call += ' (ptr, i32) ' in prefix
            counts[name] += 1
        else:
            raise ValueError(f'{unit}: ログ・キャッシュの呼出規約が一致しません: {name}')
        output.append(line)
    expected = (1, 1) if unit == LEGACY_UNIT else (0, 0)
    if (old_declaration, old_call) != expected or (old_declaration and counts[FLUSH] != 1):
        raise ValueError(f'{unit}: 固定版の型付きキャッシュ呼び出しを確認できません')
    return ''.join(output), counts, bool(references)


def isolate_provider(text):
    """ログ、キャッシュ反映、32ビットポインター検査の共有定義を公開する。"""
    names = set()
    output = []
    for line in text.splitlines(keepends=True):
        if line.startswith('define '):
            match = NAME.search(line)
            if not match:
                raise ValueError('ログ・キャッシュ提供元の定義を確認できません')
            prefix, name = line[:match.start()], match[1]
            if UNSUPPORTED_LINKAGE.search(line):
                raise ValueError('ログ・キャッシュ提供元のリンケージが一致しません: ' + name)
            if name in PROVIDERS:
                if LOCAL.search(prefix) or name in names:
                    raise ValueError('ログ・キャッシュ提供元が一意な公開定義ではありません: ' + name)
                if name in LOGS:
                    if (prefix not in ('define void ', 'define dso_local void ') or
                            not LOG_PARAMETERS.match(line[match.start():])):
                        raise ValueError(f'{name}提供元の可変引数ABIが一致しません')
                elif parse_signature(line) != (name, PROVIDER_ABI[name]):
                    raise ValueError(f'{name}提供元のABIが一致しません')
                names.add(name)
            elif not LOCAL.search(prefix):
                line = re.sub(r'^define (?:dso_local )?', 'define internal ', line)
        elif line.startswith('@') and not LOCAL_OR_IMPORTED_GLOBAL.match(line):
            raise ValueError('ログ・キャッシュ提供元に追加のグローバル定義があります')
        output.append(line)
    if names != set(PROVIDERS):
        raise ValueError('共有ログ・キャッシュの提供元が不足しています')
    return ''.join(output)


def build_host_log_cache_providers(units, native, port, output, clang, headers, cxx_headers):
    work = output / 'host-log-cache-providers'
    work.mkdir(exist_ok=True)
    source = native / 'renderer-check/host_compat.cpp'
    (_, raw), = compile_abi_sources(native, port, work, clang, headers, cxx_headers, (source,))
    provider = work / 'host-log-cache.ll'
    provider.write_text(isolate_provider(raw.read_text(encoding='utf-8')), encoding='utf-8')
    compiler = [*clang, '--no-default-config', '--target=arm64-apple-ios17.4.0', '-O2',
                '-Wno-override-module', '-ffp-contract=off', '-fno-stack-protector', '-c']
    replacements, checked = {}, []
    totals = dict.fromkeys(SYMBOLS, 0)
    for unit, (path, expected) in units.items():
        data = path.read_bytes()
        if hashlib.sha256(data).hexdigest() != expected:
            raise ValueError(f'{unit}: ログ・キャッシュ接続前のIRのハッシュが一致しません')
        original = data.decode('utf-8')
        updated, counts, seen = verify_imports(unit, original)
        if seen:
            checked.append(unit)
            for name in SYMBOLS:
                totals[name] += counts[name]
        if updated != original:
            ir = work / (unit + '.ll')
            ir.write_text(updated, encoding='utf-8')
            obj = ir.with_suffix('.o')
            subprocess.run([*compiler, ir, '-o', obj], check=True)
            replacements[unit] = obj
    if replacements.keys() != {LEGACY_UNIT} or not all(totals.values()):
        raise ValueError('固定版GC6E01のログ・キャッシュ呼び出しが不足しています')
    obj = provider.with_suffix('.o')
    subprocess.run([*compiler, provider, '-o', obj], check=True)
    summary = {'provider_source': 'renderer-check/host_compat.cpp', 'provided_symbols': list(PROVIDERS),
               'checked_calls': totals, 'checked_units': sorted(checked), 'rewritten_units': sorted(replacements),
               'provider_sha256': hashlib.sha256(source.read_bytes()).hexdigest(),
               'renderer_dependency': 'GXPC_InvalidateRange'}
    return replacements, [obj], summary

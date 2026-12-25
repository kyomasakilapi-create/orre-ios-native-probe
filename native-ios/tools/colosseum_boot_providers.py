"""GC6E01の起動入口から、型を確認した初期化処理へ接続する。"""
import hashlib
import re
import subprocess

from colosseum_boot_trace import DIAGNOSTIC, MAIN_SITES, add_boot_trace
from extra_data import replace_symbols
from function_providers import FUNCTION, NAME
from symbol_bindings import Scalar, Signature, parse_signature
from xd_static_tools import compiler_include


BOOT_IMPORTS = {
    'ARInit': ('orre_gc6e01_ARInit', Signature(Scalar('i32'), (Scalar('ptr'), Scalar('i32')))),
    'colo_gsmem_extra': ('orre_gc6e01_gsmem_extra', Signature(Scalar('i32'), ())),
}
REFERENCES = re.compile(r'@(?:' + '|'.join(BOOT_IMPORTS) + r')\b')
EARLY_CLEAR = 'orre_gc6e01_clear_startup_block'
EARLY_CLEAR_SIGNATURE = Signature(Scalar('ptr'), (Scalar('ptr'), Scalar('i32'), Scalar('i32')))
CARD_INIT_UNIT = 'game_memcard'
CARD_INIT_PROVIDER = 'orre_gc6e01_init_unmounted_card'
CARD_INIT_SIGNATURE = Signature(Scalar('void'), ())


def bind_unmounted_card(text):
    references = [line for line in text.splitlines() if re.search(r'@CARDInit\b', line)]
    owners = [NAME.search(body)[1] for body in FUNCTION.findall(text) if '@CARDInit(' in body]
    if (owners != ['memcardInit'] or len(references) != 2 or
            sum(line.startswith('declare ') for line in references) != 1 or
            any(parse_signature(line) != ('CARDInit', CARD_INIT_SIGNATURE) for line in references)):
        raise ValueError('GC6E01のメモリーカード初期化の呼出元またはABIが一致しません')
    return replace_symbols(text, {'CARDInit': CARD_INIT_PROVIDER})


def bind_early_clear(text):
    entry = re.compile(r'(^define [^\n]*@colo_game_main\([^\n]*\n)(.*?)(^\})', re.M | re.S)
    matches = list(entry.finditer(text))
    if len(matches) != 1:
        raise ValueError('GC6E01の起動入口を一意に確認できません')
    match = matches[0]
    calls = [line for line in match[2].splitlines() if '@memset(' in line]
    if (len(calls) != 1 or parse_signature(calls[0]) != ('memset', EARLY_CLEAR_SIGNATURE) or
            not re.fullmatch(r'.*\bcall ptr @memset\(ptr noundef %[-.\w]+, i32 noundef 0, i32 noundef 6144\) #\d+', calls[0])):
        raise ValueError('GC6E01の起動時に低メモリーを初期化する呼び出しが一致しません')
    body = match[2].replace(calls[0], calls[0].replace('@memset(', '@' + EARLY_CLEAR + '('))
    return text[:match.start(2)] + body + text[match.end(2):] + '\n' + EARLY_CLEAR_SIGNATURE.declaration(EARLY_CLEAR) + '\n'


def bind_boot_imports(text):
    uses = {name: [] for name in BOOT_IMPORTS}
    for line in text.splitlines():
        if not REFERENCES.search(line):
            continue
        name, signature = parse_signature(line)
        if name not in BOOT_IMPORTS or signature != BOOT_IMPORTS[name][1]:
            raise ValueError('GC6E01起動接続の型が一致しません: ' + name)
        if line.startswith('declare '):
            uses[name].append('declare')
        elif re.search(r'\bcall\s+i32\s+@' + name + r'\(', line):
            uses[name].append('call')
        else:
            raise ValueError('GC6E01起動接続に未対応の参照があります: ' + name)
    if any(sorted(kinds) != ['call', 'declare'] for kinds in uses.values()):
        raise ValueError('GC6E01起動接続の宣言または呼出し数が一致しません')
    return replace_symbols(text, {name: target for name, (target, _) in BOOT_IMPORTS.items()})


def bind_floor_table(text):
    # The old caller declares an integer return. The provider returns void and
    # mainGameThread discards the result. Keep the pointer and count intact.
    owners = [body for body in FUNCTION.findall(text) if '@fn_800FF81C(' in body]
    call = re.compile(r'^( +)(%[-.\w]+) = call i32 (@fn_800FF81C\([^\n]+)$', re.M)
    declaration = re.compile(r'^declare dso_local i32 @fn_800FF81C\(ptr noundef, i32 noundef\) #\d+$', re.M)
    if len(owners) != 1 or NAME.search(owners[0])[1] != 'mainGameThread' or len(declaration.findall(text)) != 1:
        raise ValueError('GC6E01のフロア表の呼出元と宣言が一致しません')
    body, = owners
    calls = list(call.finditer(body))
    expected = Signature(Scalar('i32'), (Scalar('ptr'), Scalar('i32')))
    if (len(calls) != 1 or parse_signature(calls[0][0]) != ('fn_800FF81C', expected) or
            len(re.findall(re.escape(calls[0][2]) + r'(?![-.\w])', body)) != 1):
        raise ValueError('GC6E01のフロア表呼出しの型または戻り値の使用が一致しません')
    text = text.replace(body, call.sub(r'\1call void \3', body), 1)
    return declaration.sub(lambda match: match[0].replace('i32 @', 'void @', 1), text)


def build_boot_providers(game_main, expected_ir_hash, output, clang, core):
    original = game_main.with_suffix('.ll').read_bytes()
    if hashlib.sha256(original).hexdigest() != expected_ir_hash:
        raise ValueError('GC6E01起動入口のIRハッシュが一致しません')
    modified = output / 'game-main-boot.ll'
    source = bind_floor_table(bind_early_clear(bind_boot_imports(original.decode('utf-8'))))
    modified.write_text(add_boot_trace(source, MAIN_SITES), encoding='utf-8')
    main_object = output / 'game-main-boot.o'
    adapter = output / 'colosseum-boot-abi.o'
    adapter_ir = adapter.with_suffix('.ll')
    common = [*clang, '--no-default-config', '--target=arm64-apple-ios17.4.0', '-O2']
    subprocess.run([*common, '-std=c11', '-ffreestanding', '-nostdinc', '-isystem',
                    compiler_include(clang), '-I' + str(core), '-Wall', '-Wextra', '-Werror',
                    '-S', '-emit-llvm', core / 'colosseum_boot_abi.c', '-o', adapter_ir], check=True)
    expected = {**dict(BOOT_IMPORTS.values()), EARLY_CLEAR: EARLY_CLEAR_SIGNATURE,
                CARD_INIT_PROVIDER: CARD_INIT_SIGNATURE}
    expected[DIAGNOSTIC] = Signature(Scalar('void'), (Scalar('ptr'),))
    names = re.compile(r'@(?:' + '|'.join(expected) + r')\(')
    seen = dict(parse_signature(line) for line in adapter_ir.read_text(encoding='utf-8').splitlines()
                if line.startswith('define ') and names.search(line))
    if seen != expected:
        raise ValueError('GC6E01起動接続とホスト実装のABIが一致しません')
    for source, obj in ((modified, main_object), (adapter_ir, adapter)):
        subprocess.run([*common, '-Wno-override-module', '-ffp-contract=off', '-fno-stack-protector',
                        '-c', source, '-o', obj], check=True)
    return main_object, adapter

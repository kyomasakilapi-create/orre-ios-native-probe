"""固定版の関数アドレスと、LLVMのスカラー呼出型に基づく静的な接続コード。"""
from dataclasses import dataclass
import re
from extra_data import split_top
from function_providers import FUNCTION, NAME


@dataclass(frozen=True)
class Scalar:
    kind: str
    extension: str = ''

    def llvm(self): return (self.extension + ' ' if self.extension else '') + self.kind
    def argument(self): return self.kind + (' ' + self.extension if self.extension else '')


@dataclass(frozen=True)
class Signature:
    result: Scalar
    arguments: tuple

    def declaration(self, name):
        return 'declare ' + self.result.llvm() + ' @' + name + '(' + ', '.join(arg.argument() for arg in self.arguments) + ')'


# このSDK関数は原作側から関数アドレスで参照され、LLVMに直接宣言が残らない。
PERF_SYNC_SETTER = 'PERFSetDrawSyncCallback'
PERF_SYNC_SIGNATURE = Signature(Scalar('void'), (Scalar('ptr'),))


def parse_signature(line):
    name = NAME.search(line)
    if not name: raise ValueError('関数名を解析できません')
    prefix = line[:name.start()]
    if re.search(r'\b(?!(?:ccc)\b)[A-Za-z0-9_]*cc\b|\bcc\s+\d+\b', prefix): raise ValueError('未対応の呼出規約です')
    match = re.search(r'\b(void|ptr|i\d+|float|double)\s*$', prefix)
    if not match: raise ValueError('戻り値はスカラー型に限定します')
    extension = re.findall(r'\b(zeroext|signext)\b', prefix)
    result = Scalar(match[1], extension[-1] if extension else '')
    begin = name.end(); depth = 1; end = begin
    while depth and end < len(line):
        depth += (line[end] == '(') - (line[end] == ')'); end += 1
    if depth: raise ValueError('引数の括弧が閉じていません')
    arguments = []
    for arg in split_top(line[begin:end - 1]):
        if not arg: continue
        if re.search(r'\b(?:byval|sret|inalloca|inreg|nest|swiftself|swifterror|preallocated)\b', arg):
            raise ValueError('未対応の引数属性です')
        kind = re.match(r'(ptr|i\d+|float|double)\b', arg)
        if not kind or 'addrspace' in arg: raise ValueError('可変引数・集約型の接続はまだ扱いません')
        ext = re.findall(r'\b(zeroext|signext)\b', arg)
        arguments.append(Scalar(kind[1], ext[-1] if ext else ''))
    return name[1].strip('"'), Signature(result, tuple(arguments))


def word_signature(signature):
    """GSスレッドの32ビット語を、コンパイル済みのスカラーABIに対応付ける。"""
    if not signature or len(signature.arguments) > 8:
        return None

    def scalar_word(scalar):
        if scalar.kind == 'i32': return 'i'
        if scalar == Scalar('ptr'): return 'p'
        if scalar.kind == 'i1' and scalar.extension in ('', 'zeroext'): return 'b'
        return {Scalar('i8', 'zeroext'): 'c', Scalar('i8', 'signext'): 'C',
                Scalar('i16', 'zeroext'): 's', Scalar('i16', 'signext'): 'S'}.get(scalar)

    result = 'v' if signature.result == Scalar('void') else scalar_word(signature.result)
    arguments = tuple(map(scalar_word, signature.arguments))
    if result is None or None in arguments:
        return None
    return result + ''.join(arguments)


def binding_ir(name, source, target, destination, integer_adaptation=False, discard_result=False):
    """引数と戻り値を明示したwrapper。集約型・引数数不一致・暗黙のptr変換は拒否する。"""
    if len(source.arguments) != len(destination.arguments): raise ValueError('引数数が一致しません: ' + name)
    lines = ['define ' + source.result.llvm() + ' @' + name + '(' +
             ', '.join(arg.argument() + ' %a' + str(i) for i, arg in enumerate(source.arguments)) + ') {', 'entry:']

    def convert(value, old, new, label, result=False):
        if old.kind == new.kind: return value
        if not integer_adaptation or not re.fullmatch(r'i\d+', old.kind) or not re.fullmatch(r'i\d+', new.kind):
            raise ValueError('型の接続は明示的な整数適応だけです: ' + name)
        a, b = int(old.kind[1:]), int(new.kind[1:])
        if b == 1 and not result: instruction = 'icmp ne ' + old.kind + ' ' + value + ', 0'
        elif b < a: instruction = 'trunc ' + old.kind + ' ' + value + ' to ' + new.kind
        else:
            if a != 1 and old.extension not in ('zeroext', 'signext'): raise ValueError('整数拡張の符号が未指定です: ' + name)
            instruction = ('sext' if old.extension == 'signext' else 'zext') + ' ' + old.kind + ' ' + value + ' to ' + new.kind
        lines.append('  %' + label + ' = ' + instruction); return '%' + label

    args = []
    for i, (old, new) in enumerate(zip(source.arguments, destination.arguments)):
        value = convert('%a' + str(i), old, new, 'v' + str(i))
        args.append(new.argument() + ' ' + value)
    call = 'call ' + destination.result.llvm() + ' @' + target + '(' + ', '.join(args) + ')'
    if source.result.kind == 'void' and (destination.result.kind == 'void' or discard_result):
        lines.extend(['  ' + call, '  ret void'])
    elif 'void' in (source.result.kind, destination.result.kind): raise ValueError('voidと非voidの戻り値は接続しません')
    else:
        lines.append('  %r = ' + call)
        value = convert('%r', destination.result, source.result, 'returned', result=True)
        lines.append('  ret ' + source.result.kind + ' ' + value)
    lines.append('}'); return '\n'.join(lines) + '\n'


MATRIX_ABI_VARIANTS = frozenset(('PSMTXInverse', 'PSMTXInvXpose', 'PSMTXRotRad', 'orre_xd_PSMTXRotRad_i32'))
MATRIX_REFERENCE = re.compile(r'@(PSMTXInverse|PSMTXInvXpose|PSMTXRotRad)\b')
CAMERA_ENTRY_POINTS = {
    'GScameraLoadCameraMatrix': Signature(Scalar('void'), (Scalar('ptr'), Scalar('i32'))),
    'GScameraLoadActiveCameraMatrix': Signature(Scalar('void'), (Scalar('i32'),)),
    'GScameraLoadProjection': Signature(Scalar('void'), (Scalar('ptr'), Scalar('ptr'))),
}
CAMERA_REFERENCE = re.compile(r'@(' + '|'.join(CAMERA_ENTRY_POINTS) + r')\(')

REL_HOOKS = frozenset(('GSfsysOSLinkPostFunc', 'GSfsysOSUnLink'))
REL_LOOKUP = re.compile(r'^  (%[\w.]+) = call ptr @colo_fn\(ptr (%[\w.]+)\)\n'
                        r'  call void \1\(\)( #[0-9]+)?$', re.M)


def bind_rel_hooks(text):
    """GSfsysの引数なしフックを、型の分かるREL入口へ切り替える。"""
    seen = set()

    def bind(match):
        head = match[0].splitlines()[0]
        name = NAME.search(head)
        if not name or name[1] not in REL_HOOKS:
            return match[0]
        if name[1] in seen:
            raise ValueError('RELの原作フックが重複しています')
        seen.add(name[1])
        body, count = REL_LOOKUP.subn(lambda call: f'  call void @orre_rel_call(ptr {call[2]}){call[3] or ""}',
                                     match[0])
        if count != 1:
            raise ValueError('RELの間接呼出しが一致しません: ' + name[1])
        return body

    output = FUNCTION.sub(bind, text)
    if seen != REL_HOOKS:
        raise ValueError('RELの原作フックが不足しています')
    return output + '\ndeclare void @orre_rel_call(ptr)\n'


def bind_quick_menu_tick(text):
    entry = re.compile(r'^(define [^\n]*\bvoid @menuDaemon\(\)[^\n]*\{\nentry:\n)', re.M)
    output, count = entry.subn(r'\1  call void @orre_rules_quick_menu_tick()\n', text)
    if count != 1:
        raise ValueError('原作メニュー周期の入口が一致しません')
    return output + '\ndeclare void @orre_rules_quick_menu_tick()\n'


def bind_player_hook(text, save):
    """セーブ作成の前後とメニュー描画に、主人公と初期ポケモンの選択を接続する。"""
    name = 'savedataCreate' if save else 'menuOffScreenDraw'
    args = 'ptr %save, ptr %name' if save else ''
    hook = 'orre_rules_player_save_created' if save else 'orre_rules_starters_draw'
    count = 0

    def bind(match):
        nonlocal count
        head = match[0].splitlines()[0]
        fn = NAME.search(head)
        if not fn or fn[1] != name:
            return match[0]
        if save and '(ptr noundef %save, ptr noundef %name)' not in head:
            raise ValueError('原作のセーブ作成時の引数が一致しません')
        after = f'  call void @{hook}({args})\n'
        body = match[0]
        if save:
            before = '  call void @orre_xd_starters_before_save(ptr %save, ptr %name)\n'
            if body.count('\nentry:\n') != 1:
                raise ValueError('原作のセーブ作成の入口が一致しません')
            body = body.replace('\nentry:\n', '\nentry:\n' + before, 1)
            after += '  call void @colo_starters_done()\n'
        body, inserted = re.subn(r'^  ret void$', after + '  ret void', body, flags=re.M)
        count += inserted
        return body

    output = FUNCTION.sub(bind, text)
    if count != 1:
        raise ValueError('原作の主人公選択の終了箇所が一致しません: ' + name)
    output += f'\ndeclare void @{hook}({"ptr, ptr" if save else ""})\n'
    if save:
        output += '\ndeclare void @orre_xd_starters_before_save(ptr, ptr)\ndeclare void @colo_starters_done()\n'
    return output


def bind_font_hooks(text):
    opened = re.compile(r'^(define [^\n]*\bptr @GSmsgFontOpen\(ptr noundef %first\)[^\n]*\{\n.*?)(^  ret ptr )', re.M | re.S)
    closing = re.compile(r'^(define [^\n]*\bi32 @GSmsgFontClose\(ptr noundef %blk\)[^\n]*\{\nentry:\n)', re.M)
    text, open_count = opened.subn(r'\1  call void @orre_xd_font_opened(ptr %first)\n\2', text)
    text, close_count = closing.subn(r'\1  call void @orre_xd_font_closing(ptr %blk)\n', text)
    if (open_count, close_count) != (1, 1):
        raise ValueError('原作フォント帳の開閉箇所が一致しません')
    return text + '\ndeclare void @orre_xd_font_opened(ptr)\ndeclare void @orre_xd_font_closing(ptr)\n'


def bind_deck_hooks(text):
    registered = re.compile(
        r'^(define [^\n]*\bvoid @deckRegister\(i32 noundef %kind, i32 noundef %id\)[^\n]*\{\n[^}]*?)(^  ret void$)',
        re.M | re.S)
    unregistering = re.compile(
        r'^(define [^\n]*\bvoid @deckUnRegister\(i32 noundef %kind, i32 noundef %id\)[^\n]*\{\nentry:\n)', re.M)
    text, loaded = registered.subn(r'\1  call void @orre_rules_deck_registered(i32 %kind, i32 %id)\n\2', text)
    text, removed = unregistering.subn(r'\1  call void @orre_rules_deck_unregistering(i32 %kind, i32 %id)\n', text)
    if (loaded, removed) != (1, 1):
        raise ValueError('原作のデッキ登録・解除箇所が一致しません')
    return (text + '\ndeclare void @orre_rules_deck_registered(i32, i32)\n'
                   'declare void @orre_rules_deck_unregistering(i32, i32)\n')


def normalize_ppc_sync(text):
    """引数のない同期命令に残った、旧コンパイラー由来の可変引数表記を外す。"""
    if '@PPCSync(' not in text:
        return text

    def normalize(match):
        line = match[0]
        if re.match(r'^declare .*\bvoid @PPCSync\((?:\.\.\.)?\)', line):
            return line.replace('@PPCSync(...)', '@PPCSync()', 1)
        if re.match(r'^\s*(?:tail )?call void(?: \(\))? @PPCSync\(\)', line):
            return line.replace('void () @PPCSync()', 'void @PPCSync()', 1)
        raise ValueError('引数なしのPPCSyncと異なる参照があります')

    return re.sub(r'^.*@PPCSync\(.*$', normalize, text, flags=re.M)


def normalize_idle_registration(text):
    """GSgappが戻り値を捨てる呼出しにSDK側のポインター型を戻す。"""
    if not re.search(r'^declare .*\bvoid @OSSetIdleFunction\(', text, re.M):
        return text
    declaration = re.compile(r'^(declare [^\n]*\b)void (@OSSetIdleFunction\(ptr noundef, ptr noundef, ptr noundef, i32 noundef\))', re.M)
    call = re.compile(r'^  call void (@OSSetIdleFunction\(ptr noundef [^\n]+\))', re.M)
    text, declarations = declaration.subn(r'\1ptr \2', text)
    text, calls = call.subn(r'  %orre.idle.registration = call ptr \1', text)
    if (declarations, calls) != (1, 1):
        raise ValueError('原作のアイドル登録の呼出しが一致しません')
    return text


def isolate_camera_entries(text):
    """関数表と直接参照を保ち、カメラ情報を保持する橋渡しから原作定義を呼ぶ。"""
    replaced = {}
    lines = text.splitlines(keepends=True)
    for index, line in enumerate(lines):
        match = CAMERA_REFERENCE.search(line)
        if not match or not line.startswith(('define ', 'declare ')):
            continue
        name, signature = parse_signature(line)
        if signature != CAMERA_ENTRY_POINTS[name]:
            raise ValueError(f'カメラ入口のABIが一致しません: {name}')
        if line.startswith('define '):
            if name in replaced:
                raise ValueError(f'カメラ定義が重複しています: {name}')
            lines[index] = line.replace('@' + name + '(', '@orre_xd_original_' + name + '(', 1)
            replaced[name] = signature
    if not replaced:
        return text, replaced
    declarations = ''.join(signature.declaration(name) + '\n' for name, signature in replaced.items())
    return ''.join(lines) + '\n' + declarations, replaced


def normalize_matrix_abi(text):
    """捨てられた逆行列の戻り値と、charの回転軸に対する32ビット呼出しを整理する。"""
    discarded = 0

    def normalize(match):
        nonlocal discarded
        line = match[0]
        name, signature = parse_signature(line)
        if not line.startswith('declare ') and 'call ' not in line[:line.index('@')]:
            raise ValueError(f'行列関数に未知の参照形式があります: {name}')
        if name == 'PSMTXRotRad':
            if signature.result != Scalar('void') or signature.arguments not in (
                (Scalar('ptr'), Scalar('i8', 'signext'), Scalar('float')),
                (Scalar('ptr'), Scalar('i32'), Scalar('float')),
            ):
                raise ValueError('回転軸のABIが一致しません')
            if signature.arguments[1] == Scalar('i32'):
                return line.replace('@PSMTXRotRad(', '@orre_xd_PSMTXRotRad_i32(', 1)
        else:
            if signature.arguments != (Scalar('ptr'), Scalar('ptr')) or signature.result not in (Scalar('void'), Scalar('i32')):
                raise ValueError(f'逆行列のABIが一致しません: {name}')
            if signature.result == Scalar('void'):
                line = line.replace('void @' + name + '(', 'i32 @' + name + '(', 1)
                if not line.startswith('declare '):
                    # 名前付きの結果で既存の番号付きSSA値をずらさない。
                    discarded += 1
                    indent = len(line) - len(line.lstrip())
                    line = line[:indent] + f'%orre.matrix.discard.{discarded} = ' + line[indent:]
                return line
        return line

    if not MATRIX_REFERENCE.search(text):
        return text
    return re.sub(r'^.*@(PSMTXInverse|PSMTXInvXpose|PSMTXRotRad)\b.*$', normalize, text, flags=re.M)


UNLOADS = {
    'colo.game_floorRead._ZL10_unloadWZXPvmm': 'Unload__12WazaSequenceFPUc',
    'colo.game_floorRead._ZL10_unloadPKXPvmm': 'Unload__13ModelSequenceFPUc',
}


def restore_unload_arguments(text, mapping=UNLOADS):
    """元のコールバックが受け取る資源ptrをUnloadへ渡す。引数を捏造しない。"""
    found = set(); result = []; previous = 0
    for match in FUNCTION.finditer(text):
        name = NAME.search(match[0].splitlines()[0])
        if not name or name[1].strip('"') not in mapping: continue
        caller = name[1].strip('"'); target = mapping[caller]; body = match[0]
        if not re.search(r'@' + re.escape(name[1]) + r'\(ptr noundef %p,', body.splitlines()[0]):
            raise ValueError('固定版のUnloadコールバックの型が変わりました')
        old = 'call void @' + target + '()'
        if body.count(old) != 1: raise ValueError('固定版のUnload呼出し数が一致しません')
        body = body.replace(old, 'call void @' + target + '(ptr noundef %p)')
        result.extend([text[previous:match.start()], body]); previous = match.end(); found.add(caller)
    if found != mapping.keys(): raise ValueError('固定版のUnloadコールバックが不足しています')
    result.append(text[previous:]); output = ''.join(result)
    for target in mapping.values():
        pattern = r'^(declare [^\n]*?@' + re.escape(target) + r')\(\)'
        output, count = re.subn(pattern, r'\1(ptr noundef)', output, flags=re.M)
        if count != 1: raise ValueError('固定版のUnload宣言数が一致しません')
    return output


def retain_functions(text, names):
    """別の単位にある静的関数表から参照するODR関数を、最適化による消去から保持する。"""
    names = sorted(set(names))
    defined = {NAME.search(m[0].splitlines()[0])[1].strip('"') for m in FUNCTION.finditer(text)}
    if not set(names) <= defined: raise ValueError('保持対象の定義がありません')
    if '@llvm.compiler.used =' in text: raise ValueError('既存のcompiler.usedとの統合は未対応です')
    pointers = ', '.join('ptr @' + name for name in names)
    return text + f'\n@llvm.compiler.used = appending global [{len(names)} x ptr] [{pointers}], section "llvm.metadata"\n'

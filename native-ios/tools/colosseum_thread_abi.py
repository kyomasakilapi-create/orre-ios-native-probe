"""GC6E01の固定版で異なるスレッドAPIのABIを共有スケジューラーへ合わせる。"""
import re

from extra_data import replace_symbols
from symbol_bindings import Scalar, Signature, parse_signature


P = Scalar('ptr')
I = Scalar('i32')
H = Scalar('i16', 'zeroext')
V = Scalar('void')
CREATE = 'OSCreateThread'
RESUME = 'OSResumeThread'
ENABLE = 'OSEnableScheduler'
PRIORITY = 'OSSetThreadPriority'
CURRENT = 'OSGetCurrentThread'
IDLE = 'OSSetIdleFunction'
CREATE_ARGS = (P, P, P, P, I, I)
ADAPTERS = {
    (CREATE, 'void'): Signature(V, (*CREATE_ARGS, H)),
    (CREATE, 'void_word'): Signature(V, (*CREATE_ARGS, I)),
    (RESUME, 'void'): Signature(V, (P,)),
    (ENABLE, 'void'): Signature(V, ()),
    (PRIORITY, 'void'): Signature(V, (P, I)),
    (CURRENT, 'word'): Signature(I, ()),
    (IDLE, 'clear'): Signature(V, (I, I, I, I)),
}
CALLERS = {
    'game_main': {IDLE: ('clear', 1)},
    'game_main_tail': {CREATE: ('void_word', 1), RESUME: ('void', 1), ENABLE: ('void', 1)},
    'game_menu_menu_exact_8007B350': {CREATE: ('void_word', 1), RESUME: ('void', 1)},
    'game_gbaCommunication_candidate_80091DA4': {CREATE: ('void', 2), RESUME: ('void', 2), PRIORITY: ('void', 2)},
    'game_gbaCommunication_exact_80092FC8': {CREATE: ('void', 3), RESUME: ('void', 3), PRIORITY: ('void', 8)},
    'game_gbaCommunication_exact_800937F4': {CURRENT: ('word', 3), PRIORITY: ('void', 3)},
    'game_gbaCommunication_exact_80093B04': {CURRENT: ('word', 1), PRIORITY: ('void', 1)},
}


def normalize_thread_abi(unit, text):
    expected = CALLERS[unit]
    names = re.compile(r'@(' + '|'.join(expected) + r')\b(?![-\w.$])')
    calls, declarations = dict.fromkeys(expected, 0), dict.fromkeys(expected, 0)
    for line in text.splitlines():
        refs = list(names.finditer(line))
        if not refs:
            continue
        name = refs[0][1]
        suffix, _ = expected[name]
        if len(refs) != 1 or parse_signature(line) != (name, ADAPTERS[name, suffix]):
            raise ValueError(f'{unit}: スレッドのABIが一致しません: {name}')
        if line.startswith('declare '):
            declarations[name] += 1
        elif re.search(r'\bcall\b', line[:refs[0].start()]):
            if name == IDLE and not re.search(r'@OSSetIdleFunction\(i32 noundef 0(?:, i32 noundef 0){3}\)', line):
                raise ValueError(f'{unit}: スレッドのアイドル解除の引数が一致しません')
            calls[name] += 1
        else:
            raise ValueError(f'{unit}: スレッドの未確認の参照が存在します: {name}')
    if calls != {name: count for name, (_, count) in expected.items()} or any(n != 1 for n in declarations.values()):
        raise ValueError(f'{unit}: スレッドの呼び出し数または宣言数が一致しません')
    return replace_symbols(text, {name: f'orre_gc6e01_{name}_{suffix}' for name, (suffix, _) in expected.items()})

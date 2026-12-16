"""GC6E01の起動時に登録する例外処理のゲストアドレスと型を照合する。"""
import re

from symbol_bindings import Scalar, Signature, parse_signature
from extra_data import replace_symbols


UNIT = 'game_main_tail'
CALLER = 'fn_80006250'
CALLBACK = 'fn_80006378'
CALLBACK_ADDRESS = 0x80006378
SETTER = 'OSSetErrorHandler'
ERROR_ADAPTER = 'orre_gc6e01_set_error_handler'
SETTER_ABI = Signature(Scalar('void'), (Scalar('i32'), Scalar('ptr')))
ERRORS = (0, 1, 2, 3, 5, 11, 13, 14, 15, 16, 6, 10, 12)
SSA = r'%[-\w.$]+'
REFERENCE = re.compile(r'@"?OSSetErrorHandler"?(?![-\w.$])')
DEFINITION = re.compile(r'^define\s+[^\n]*@([-\w.$]+)\(')
CALL = re.compile(rf'\s+call void @OSSetErrorHandler\(i32 noundef (\d+), ptr noundef ({SSA})\) #\d+')
BASE = re.compile(rf'\s+({SSA}) = load i64, ptr @orre_guest_base, align 8')
ADDRESS = re.compile(rf'\s+({SSA}) = add i64 ({SSA}), {CALLBACK_ADDRESS}')
POINTER = re.compile(rf'\s+({SSA}) = inttoptr i64 ({SSA}) to ptr')
CALLBACK_TYPE = re.compile(rf'^define (?:dso_local )?void @{CALLBACK}\(i32 noundef {SSA}, ptr noundef {SSA}, \.\.\.\)')
DECREMENTER_HANDLER = 'fn_800064A0'
DECREMENTER_ADDRESS = 0x800064A0
DECREMENTER_SETTER = '__OSSetExceptionHandler'
DECREMENTER_ABI = Signature(Scalar('void'), (Scalar('i32'), Scalar('ptr')))
DECREMENTER_REFERENCE = re.compile(r'@"?__OSSetExceptionHandler"?(?![-\w.$])')
DECREMENTER_CALL = re.compile(rf'\s+call void @{DECREMENTER_SETTER}\(i32 noundef 8, ptr noundef ({SSA})\) #\d+')
DECREMENTER_POINTER_ADD = re.compile(rf'\s+({SSA}) = add i64 ({SSA}), {DECREMENTER_ADDRESS}')
DECREMENTER_RETURN = 'orre_gc6e01_return_from_decrementer'
DECREMENTER_RETURN_ABI = Signature(Scalar('void'), (Scalar('ptr'),))


def verify_error_handler(unit, ir):
    if unit != UNIT:
        if REFERENCE.search(ir):
            raise ValueError(f'{unit}: 固定版の例外処理登録が別の単位にあります')
        return
    declarations = callbacks = 0
    bases, addresses, pointers = set(), set(), set()
    calls = []
    function = None
    for line in ir.splitlines():
        if definition := DEFINITION.match(line):
            function = definition[1]
            if function == CALLBACK and CALLBACK_TYPE.match(line):
                callbacks += 1
        elif line == '}':
            function = None
        elif function == CALLER:
            if match := BASE.fullmatch(line):
                bases.add(match[1])
            elif (match := ADDRESS.fullmatch(line)) and match[2] in bases:
                addresses.add(match[1])
            elif (match := POINTER.fullmatch(line)) and match[2] in addresses:
                pointers.add(match[1])
        if not REFERENCE.search(line):
            continue
        if line.startswith('declare ') and parse_signature(line) == (SETTER, SETTER_ABI):
            declarations += 1
        elif function == CALLER and (match := CALL.fullmatch(line)) and match[2] in pointers:
            calls.append(int(match[1]))
        else:
            raise ValueError(f'{unit}: 固定版の例外処理登録のABIまたは呼出元が一致しません')
    if declarations != 1 or callbacks != 1 or tuple(calls) != ERRORS:
        raise ValueError(f'{unit}: 固定版の例外処理登録と可変引数コールバックが一致しません')


def verify_decrementer_handler(unit, ir):
    if unit != UNIT:
        if DECREMENTER_REFERENCE.search(ir):
            raise ValueError(f'{unit}: 固定版のDecrementer例外登録が別の単位にあります')
        return
    declarations = callbacks = calls = 0
    bases, addresses, pointers = set(), set(), set()
    function = None
    for line in ir.splitlines():
        if definition := DEFINITION.match(line):
            function = definition[1]
            if function == DECREMENTER_HANDLER and parse_signature(line) == (DECREMENTER_HANDLER, DECREMENTER_ABI):
                callbacks += 1
        elif line == '}':
            function = None
        elif function == CALLBACK:
            if match := BASE.fullmatch(line):
                bases.add(match[1])
            elif (match := DECREMENTER_POINTER_ADD.fullmatch(line)) and match[2] in bases:
                addresses.add(match[1])
            elif (match := POINTER.fullmatch(line)) and match[2] in addresses:
                pointers.add(match[1])
        if not DECREMENTER_REFERENCE.search(line):
            continue
        if line.startswith('declare ') and parse_signature(line) == (DECREMENTER_SETTER, DECREMENTER_ABI):
            declarations += 1
        elif function == CALLBACK and (match := DECREMENTER_CALL.fullmatch(line)) and match[1] in pointers:
            calls += 1
        else:
            raise ValueError(f'{unit}: 固定版のDecrementer例外登録のABIまたは呼出元が一致しません')
    if (declarations, callbacks, calls) != (1, 1, 1):
        raise ValueError(f'{unit}: 固定版のDecrementer例外登録とコールバックが一致しません')


def normalize_error_handler(unit, ir):
    verify_error_handler(unit, ir)
    return REFERENCE.sub('@' + ERROR_ADAPTER, ir)


def normalize_decrementer_return(unit, ir):
    verify_decrementer_handler(unit, ir)
    references = [line for line in ir.splitlines() if re.search(r'@OSLoadContext(?![-\w.$])', line)]
    if unit != UNIT and not references:
        return ir
    if unit == UNIT and len(references) == 2 and all(parse_signature(line) == ('OSLoadContext', DECREMENTER_RETURN_ABI)
                                                   for line in references):
        handler = re.search(rf'^define [^\n]*@{DECREMENTER_HANDLER}\([^\n]*\n(.*?)(?=^\}})', ir, re.M | re.S)
        if handler and re.search(rf'^\s+call void @OSLoadContext\(ptr noundef {SSA}\) #\d+\n  ret void\n\Z',
                                 handler[1], re.M) and sum(line.startswith('declare ') for line in references) == 1:
            return replace_symbols(ir, {'OSLoadContext': DECREMENTER_RETURN})
    raise ValueError(f'{unit}: 固定版Decrementer例外の復帰ABIまたは末尾の呼出し位置が一致しません')

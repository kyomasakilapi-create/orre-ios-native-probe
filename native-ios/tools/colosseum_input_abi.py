"""固定版GC6E01のPAD／SI宣言を、既存の共有実装と同じ呼出ABIへそろえる。"""
import re

from extra_data import replace_symbols
from function_providers import FUNCTION, NAME


INPUT_UNITS = frozenset(('game_main', 'game_input_input', 'game_menu_menu_candidate_r47_80079C1C'))
MOTOR_UNIT = 'game_input_input'
MOTOR_SYMBOL = 'fn_800AB4FC'
MOTOR_PROVIDER = 'PADControlAllMotors'
MOTOR_CALLERS = {'inputUpdateMotors', 'GSinputInit'}
RESET_PROVIDER = 'PADReset'
PAD_PROBE = 'colo_pad_probe'


def replace_checked(text, pattern, replacement, count, symbol):
    updated, found = re.subn(pattern, replacement, text, flags=re.M)
    if found != count:
        raise ValueError('GC6E01の入力呼び出しまたは宣言が一致しません: ' + symbol)
    return updated


def normalize_motor_abi(unit, text):
    """固定版の4個のBE32を、既存PAD実装へ同じポインターで渡す。"""
    references = re.findall(r'@"?' + MOTOR_SYMBOL + r'"?(?![-\w.$])', text)
    if unit != MOTOR_UNIT:
        if references:
            raise ValueError(f'{unit}: 未確認の振動コマンド呼び出しがあります')
        return text
    declaration = r'^declare dso_local void @' + MOTOR_SYMBOL + r'\(ptr noundef\) #\d+$'
    call = r'^  call void @' + MOTOR_SYMBOL + r'\(ptr noundef %[-\w.$]+\) #\d+$'
    callers = [NAME.search(body)[1] for body in FUNCTION.findall(text) if re.search(call, body, re.M)]
    if (len(references) != 3 or len(re.findall(declaration, text, re.M)) != 1 or
            len(callers) != len(MOTOR_CALLERS) or set(callers) != MOTOR_CALLERS):
        raise ValueError(f'{unit}: 振動コマンドの宣言または呼出ABIが一致しません')
    return replace_symbols(text, {MOTOR_SYMBOL: MOTOR_PROVIDER})


def normalize_pad_reset(text):
    # The fixed GC6E01 SDK identifies 800AAD34 as PADReset. GSinputRead
    # passes the channel mask and discards the result.
    callers = [body for body in FUNCTION.finditer(text) if '@fn_800AAD34(' in body[0]]
    if (len(callers) != 1 or NAME.search(callers[0][0])[1] != 'GSinputRead' or
            len(re.findall(r'@fn_800AAD34\(', text)) != 2 or '%orre.pad.reset.status' in text):
        raise ValueError('GC6E01のPADReset呼出元が一致しません')
    text = replace_checked(text, r'^(  )call void @fn_800AAD34(\(i32 noundef %[-.\w]+\) #\d+)$',
                           r'\1%orre.pad.reset.status = call i32 @PADReset\2', 1, RESET_PROVIDER)
    return replace_checked(text, r'^(declare dso_local )void @fn_800AAD34(\(i32 noundef\) #\d+)$',
                           r'\1i32 @PADReset\2', 1, RESET_PROVIDER)


def normalize_pad_probe(text):
    references = [line for line in text.splitlines() if f'@{PAD_PROBE}(' in line]
    owners = [NAME.search(body)[1] for body in FUNCTION.findall(text) if f'@{PAD_PROBE}(' in body]
    signature = re.compile(r'\bi32 @colo_pad_probe\(i32 noundef(?: %[-.\w]+)?\) #\d+$')
    if (owners != ['inputPadCallback'] or len(references) != 3 or
            sum(line.startswith('declare ') for line in references) != 1 or
            any(not signature.search(line) for line in references)):
        raise ValueError('GC6E01のPAD接続照会が一致しません')
    return replace_symbols(text, {PAD_PROBE: 'SIProbe'})


def normalize_input_abi(unit, text):
    if unit == 'game_main':
        name = 'PADRecalibrate'
        result = '%orre.pad.recalibrate.status'
        if result in text:
            raise ValueError('GC6E01の入力呼び出し用のSSA名が既に使われています')
        # 返値を無視する元の呼び出しを、実装と同じi32の呼び出しとして明示する。
        text = replace_checked(text, r'^(  )call void (@PADRecalibrate\(i32 noundef -268435456\) #\d+)$',
                               r'\1' + result + r' = call i32 \2', 1, name)
        return replace_checked(text, r'^(declare dso_local )void (@PADRecalibrate\(i32 noundef\) #\d+)$',
                               r'\1i32 \2', 1, name)
    if unit == 'game_input_input':
        name = 'SISetSamplingRate'
        definitions = [match for match in FUNCTION.finditer(text) if '@SISetSamplingRate(' in match[0]]
        if len(definitions) != 1:
            raise ValueError('GC6E01のSIサンプリング設定関数を一意に確認できません')
        definition, = definitions
        call = re.compile(r'^  (%[-\w.$]+) = call i32 (@SISetSamplingRate\(i32 noundef 11\) #\d+)$', re.M)
        matches = list(call.finditer(definition[0]))
        if len(matches) != 1 or len(re.findall(re.escape(matches[0][1]) + r'(?![-\w.$])', definition[0])) != 1:
            raise ValueError('GC6E01のSIサンプリング設定の返値が未使用であることを確認できません')
        body = call.sub(r'  call void \2', definition[0])
        text = text[:definition.start()] + body + text[definition.end():]
        return replace_checked(text, r'^(declare dso_local )i32 (@SISetSamplingRate\(i32 noundef\) #\d+)$',
                               r'\1void \2', 1, name)
    if unit == 'game_menu_menu_candidate_r47_80079C1C':
        name = 'SIProbe'
        # 可変引数の宣言に対する実際の2呼び出しは、どちらも明示的にi32(i32)になっている。
        text = replace_checked(text, r'^(  %[-\w.$]+ = call i32) \(i32\)( @SIProbe\(i32 noundef 1\) #\d+)$',
                               r'\1\2', 2, name)
        return replace_checked(text, r'^(declare dso_local i32 @SIProbe)\(\.\.\.\)( #\d+)$',
                               r'\1(i32)\2', 1, name)
    return text

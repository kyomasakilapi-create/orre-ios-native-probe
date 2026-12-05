"""固定版XD・コロシアムのC/C++ソースと既存LLVM IRを、バイト順・幅・算術の観点から集計する。"""

import argparse
from collections import Counter, defaultdict
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys

from rewrite_ios_ir import rewrite_musyx_interpolation

PINS = Path(__file__).with_name('game-matrix-pins.json')
SOURCE_TYPES = {'.c', '.h', '.cpp', '.cc', '.cxx', '.cp', '.c++', '.cppm', '.hpp', '.hh', '.h++',
                '.inc', '.inl', '.s', '.asm', '.m', '.mm'}
SOURCE_IGNORED = re.compile(r'R"([^()\s\\]{0,16})\(.*?\)\1"|/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'', re.S)
SOURCE_RULES = {
    'バイト順変換名': r'\b(?:[MS][DW](?:16|32|64|F|D)|(?:OSSwap|OSSWAP|bswap|__builtin_bswap|READ_BE|WRITE_BE)\w*|[bl]e(?:16|32|64)toh|hto[bl]e(?:16|32|64))\b',
    '固定幅整数へのポインターキャスト': r'\(\s*(?:(?:const|volatile|signed|unsigned)\s+)*(?:[us](?:8|16|32|64)|u?int(?:8|16|32|64)_t|float|double)\s*(?:(?:const|volatile)\s+)*\*\s*\)',
    'ホストABIで幅が変わり得る型名': r'\b(?:long|size_t|ssize_t|ptrdiff_t|u?intptr_t)\b',
    'ビットフィールド候補': r'\b(?:[us](?:8|16|32|64)|u?int(?:8|16|32|64)_t|unsigned|signed|int|bool)\s+\w+\s*:\s*\d+\b',
    'パック指定': r'\bpacked\b|\bpragma\s+pack\b',
    'キャッシュ別名候補': r'\bOS(?:CachedToUncached|UncachedToCached)\b|(?i:0x(?:40000000|c0000000))(?:[uUlL]+)?\b',
    '明示的なオーバーフロー検査名': r'\b(?:__builtin_(?:add|sub|mul)_overflow\w*|(?:UINT|INT)(?:8|16|32|64)?_MAX|SIZE_MAX)\b',
}
SOURCE_RULES = {name: re.compile(rule) for name, rule in SOURCE_RULES.items()}

VALUE = r'%(?:[-a-zA-Z0-9.$_]+|"[^"\n]+")'
SYMBOL = r'@(?:[-a-zA-Z0-9.$_]+|"[^"\n]+")'
OPERAND = rf'(?:{VALUE}|{SYMBOL}|-?\d+)'
FUNCTION = re.compile(r'^define .*?(' + SYMBOL + r')\(')
ASSIGNMENT = re.compile(r'^\s*(' + VALUE + r') = (.*)$')
SWAP = re.compile(r'\bcall i(16|32|64) @llvm\.bswap\.i\1\(')
SWAP_INPUT = re.compile(r'\(i(?:16|32|64) (' + VALUE + r')\)')
LOAD = re.compile(r'load (?:atomic |volatile )?(i16|i32|i64|float|double|ptr), ptr (.*)')
STORE = re.compile(r'\s*store (?:atomic |volatile )?(i16|i32|i64|float|double|ptr) (.*?), ptr (.*)')
BITCAST = re.compile(r'bitcast (?:float|double|i32|i64) (' + VALUE + r') to (?:float|double|i32|i64)\b')
POINTER_WORD = re.compile(r'ptrtoint ptr (.*) to i32\b')
WORD_EXTENDED = re.compile(r'^zext i32 (' + VALUE + r') to i64\b')
SUM_ADDRESS = re.compile(r'^add (?:nuw |nsw )*i64 (' + OPERAND + r'), (' + OPERAND + r')')
NULLABLE_ADDRESS = re.compile(r'^select i1 .*?, i64 0, i64 (' + VALUE + r')')
RECONSTRUCT_POINTER = re.compile(r'^inttoptr i64 (' + VALUE + r') to ptr\b')
INT_LITERAL_POINTER = re.compile(r'inttoptr \(i(32|64) (-?\d+) to ptr\)')
POINTER_ROUND_TRIP = re.compile(r'ptrtoint (?:\(ptr |ptr )(inttoptr \(i32 -?\d+ to ptr\)) to i32\b')
ALIAS_GEP = re.compile(r'getelementptr(?: inbounds)? i8, ptr .*?, i(?:32|64) -?1073741824(?:[, ]|$)')
ALIAS_DISPLACEMENT = re.compile(r'(?:add|sub|or|xor) (?:nuw |nsw |disjoint )*i(?:32|64) (.*), (?:1073741824|-1073741824)\b')
ARITHMETIC = re.compile(r'^(add|sub|mul|shl|lshr|ashr) ((?:(?:nuw|nsw|exact) )*)i(8|16|32|64) (.*), (' + OPERAND + r')\b')
WIDE_TO_WORD = re.compile(r'^trunc i(?:64|128) (.*) to i32\b')
WORD_MULTIPLY = re.compile(r'^mul (?:(?:nsw|nuw) )*i32 ')
WORD_OPERANDS = re.compile(r'(' + OPERAND + r'), (' + OPERAND + r')')
ALIGN = re.compile(r', align (\d+)\b')
LIMITED_COUNT = re.compile(r'^(and|urem) i\d+ (.*), (\d+)\b')
EXTENDED_COUNT = re.compile(r'^zext i(\d+) .* to i(\d+)\b')
SIGNED_WORD = re.compile(r'^sext i([1-9][0-9]*) .* to i32\b')
STAGES = ('raw', 'arm', 'ios')

DESCRIPTIONS = {
    'bswap': 'LLVMの明示的なバイト反転。反転する意味の妥当性は呼出し元の形式に依存する。',
    'scalar_mem_swapped': '同じ関数のSSAで読み書きとバイト反転が直結する。float/doubleのbitcast経由も含む。',
    'scalar_mem_byte_invariant': '同じバイト値だけで構成される定数を書き込む。バイト順で結果は変わらない。',
    'scalar_mem_unpaired': '同じ関数で直接の反転を確認できない。ゼロ等の順序不変ストアを除く。スタック、ホスト専用データ、変換済み定数、別関数の変換も含む。',
    'scalar_mem_host_base': 'iOS変換器が追加したホスト幅のゲスト窓基点。ホスト順の読み込み。',
    'pointer_mem': 'ホスト幅ptrを読み書きする。ホスト所有の一時値かゲスト形式との境界かは保留。',
    'under_aligned': '読み書きに指定されたアラインメントが値の幅未満。形式と利用先を要確認。',
    'ptr_word_swap_store': 'ポインターの下位32bitが反転され、i32として格納される。値がゲスト由来であることは別途要確認。',
    'ptr_word_rebased': '下位32bitをゼロ拡張し、実行時基点または上流固定基点を加えてポインターへ戻すSSA経路を確認。',
    'ptr_word_other': 'ポインターからi32への変換。論理アドレスの抽出とホスト値の切り落としを区別する要確認箇所。',
    'wide_word': 'i64以上からi32への切り落とし。ゲスト語幅への収納と算術結果の溢れを区別する要確認箇所。',
    'literal_roundtrip': '同じ式でi32→ptr→i32に戻す。ポインター値を渡したり参照したりしない。',
    'literal_ptr_argument': 'i32由来の定数ポインターを直接呼出しに渡す。ABI境界か生アドレスかを要確認。',
    'literal_ptr_memory': 'i32由来の定数ポインターを直接読み書きのアドレスに使う。配置を要確認。',
    'literal_ptr_other': 'i32由来の定数ポインターが残存。経路を要確認。',
    'fixed_base_literal': '上流の固定基点1TiBにゲストアドレスを加えた定数。iOS段階に残る場合は要確認。',
    'dynamic_guest_base': 'iOS変換が実行時のゲスト窓の基点を読み込む。読み込む回数を数える。',
    'alias_address': 'ポインターに±0x40000000を加算、または32bitポインター値に同じ定数を演算。窓の別名と利用先を要確認。',
    'multiply_then_shift32': 'i32の乗算結果を直接右シフトする。先に32bitで丸める意図か、幅の不足かを要確認。',
    'multiply_range_fits_word': '既知の定数・拡張・マスク等から求めた積の値域が、右シフトの符号解釈で32bitに収まる。',
    'multiply_range_may_exceed_word': '求めた保守的な値域が32bitを超える。実際の入力の相関、先に丸める契約、到達性は未確認。',
    'multiply_range_unknown': '関数内の定数・拡張・マスク等から乗数の値域を得られない。',
    'shift_proven_range': '定数、マスク、剰余、狭い整数のゼロ拡張の範囲が、シフト幅より小さい。',
    'shift_review': 'この検査ではシフト量の範囲を証明できない。分岐条件による制約は手動確認の対象。',
    'shift_constant_outside': '数値定数のシフト量が命令幅の範囲外。分岐の到達性は未確認。',
    'nsw': '符号付きで溢れないというLLVM命令の仮定。到達範囲の証明は別途必要。',
    'nuw': '符号なしで溢れないというLLVM命令の仮定。到達範囲の証明は別途必要。',
}
DETAIL = {'alias_address', 'literal_ptr_memory', 'literal_ptr_argument', 'literal_ptr_other',
          'multiply_then_shift32', 'multiply_range_may_exceed_word', 'shift_constant_outside'}


def git(directory, *args):
    return subprocess.check_output(['git', '-C', str(directory), *args])


def source_inventory(directory, commit):
    if git(directory, 'rev-parse', '--verify', f'{commit}^{{commit}}').decode().strip() != commit:
        raise ValueError(f'固定コミットを確認できません: {commit}')
    files = []
    gitlinks = []
    for item in git(directory, 'ls-tree', '-r', '-z', commit).split(b'\0'):
        if not item:
            continue
        header, name = item.split(b'\t', 1)
        mode, kind, oid = header.split()
        path = name.decode('utf-8')
        if kind == b'commit':
            gitlinks.append(path)
        elif kind == b'blob' and mode != b'120000' and Path(path).suffix.lower() in SOURCE_TYPES:
            files.append((path, oid))
    units = defaultdict(Counter)
    byte_count = 0
    with subprocess.Popen(['git', '-C', str(directory), 'cat-file', '--batch'],
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
        for path, oid in files:
            proc.stdin.write(oid + b'\n')
            proc.stdin.flush()
            _, file_type, length = proc.stdout.readline().split()
            body = proc.stdout.read(int(length))
            if file_type != b'blob' or len(body) != int(length) or proc.stdout.read(1) != b'\n':
                raise ValueError(f'Git blobを読み切れません: {path}')
            byte_count += len(body)
            code = SOURCE_IGNORED.sub(' ', body.decode('utf-8', errors='replace'))
            scope = '/'.join(path.split('/')[:2])
            units[scope].update({name: sum(1 for _ in rule.finditer(code)) for name, rule in SOURCE_RULES.items()})
        proc.stdin.close()
        if proc.wait():
            raise RuntimeError('git cat-file --batchに失敗しました')
    return {'コミット': commit, '対象': '固定ツリー全体', '拡張子': sorted(SOURCE_TYPES),
            'ファイル数': len(files), 'バイト数': byte_count,
            '集計': dict(sum(units.values(), Counter())), 'ディレクトリー別': units, '未走査Gitリンク': gitlinks}


def is_shift_in_range(amount, width, defs):
    if re.fullmatch(r'-?\d+', amount):
        return 0 <= int(amount) < width
    definition = defs.get(amount, '')
    limited = LIMITED_COUNT.match(definition)
    if limited:
        operation, _, constant = limited.groups()
        value = int(constant)
        return value < width if operation == 'and' else 0 < value <= width
    extended = EXTENDED_COUNT.match(definition)
    return extended is not None and (1 << int(extended[1])) <= width


def rebased_words(defs, word_conversions):
    if not word_conversions:
        return set()
    bases = {'1099511627776'}
    widened = {}
    added = {}
    found = set()
    for value, operation in defs.items():
        if operation.startswith('load i64, ptr @orre_guest_base, align '):
            bases.add(value)
        elif (extend := WORD_EXTENDED.match(operation)) and extend[1] in word_conversions:
            widened[value] = extend[1]
        elif addition := SUM_ADDRESS.match(operation):
            left, right = addition.groups()
            if left in bases and right in widened:
                added[value] = widened[right]
            elif right in bases and left in widened:
                added[value] = widened[left]
        elif (nullable := NULLABLE_ADDRESS.match(operation)) and nullable[1] in added:
            added[value] = added[nullable[1]]
        elif (pointer := RECONSTRUCT_POINTER.match(operation)) and pointer[1] in added:
            found.add(added[pointer[1]])
    return found


def byte_invariant_value(value, data_type, width):
    if data_type in {'float', 'double'}:
        return value == '0.000000e+00'
    if not value.lstrip('-').isdigit():
        return False
    word = int(value) & ((1 << (8 * width)) - 1)
    return word == (word & 255) * int.from_bytes(b'\x01' * width, 'little')


def word_bounds(signed):
    return (-(1 << 31), (1 << 31) - 1) if signed else (0, (1 << 32) - 1)


def operand_range(value, signed, defs, depth=3):
    if value.lstrip('-').isdigit():
        number = int(value) & 0xffffffff
        if signed and number >= (1 << 31):
            number -= 1 << 32
        return number, number
    operation = defs.get(value, '')
    if extend := EXTENDED_COUNT.match(operation):
        width = int(extend[1])
        if width < 32 and extend[2] == '32':
            return 0, (1 << width) - 1
    if signed and (extend := SIGNED_WORD.match(operation)):
        width = int(extend[1])
        if width < 32:
            return -(1 << (width - 1)), (1 << (width - 1)) - 1
    low, high = word_bounds(signed)
    if limited := LIMITED_COUNT.match(operation):
        operator, _, constant = limited.groups()
        upper = int(constant) - (operator == 'urem')
        if 0 <= upper <= high:
            return 0, upper
    if depth and (arithmetic := ARITHMETIC.match(operation)):
        operator, _, width, left, right = arithmetic.groups()
        if width == '32' and operator in {'add', 'sub'}:
            a = operand_range(left, signed, defs, depth - 1)
            b = operand_range(right, signed, defs, depth - 1)
            if a is not None and b is not None:
                if operator == 'add':
                    lower, upper = a[0] + b[0], a[1] + b[1]
                else:
                    lower, upper = a[0] - b[1], a[1] - b[0]
                if low <= lower <= upper <= high:
                    return lower, upper
    return None


class Findings:
    def __init__(self):
        self.counts = Counter()
        self.units = defaultdict(Counter)
        self.details = defaultdict(list)

    def record(self, category, unit, function, line, **metadata):
        self.counts[category] += 1
        self.units[category][unit] += 1
        items = self.details[category]
        if category in DETAIL or len(items) < 4:
            items.append({'単位': unit, '関数': function, 'IR行': line, **metadata})

    def report(self):
        return {'集計': dict(self.counts), '単位別': self.units, '詳細または例': self.details}


def scan_function(lines, function, unit, results):
    defs = {}
    for _, line in lines:
        definition = ASSIGNMENT.match(line)
        if definition:
            defs[definition[1]] = definition[2]
    swaps_to = {}
    swaps = set()
    bitcasts_from = {}
    word_conversions = set()
    stores = set()
    for variable, operation in defs.items():
        if operation.startswith('bitcast ') and (bitcast := BITCAST.match(operation)):
            bitcasts_from[variable] = bitcast[1]
        elif operation.startswith('ptrtoint ptr ') and POINTER_WORD.match(operation):
            word_conversions.add(variable)
        elif '@llvm.bswap.' in operation and SWAP.search(operation):
            swaps.add(variable)
            if swap_input := SWAP_INPUT.search(operation):
                swaps_to[variable] = swap_input[1]
    reversed_values = set(swaps_to.values())
    loaded_swaps = reversed_values | {bitcasts_from.get(value, value) for value in reversed_values}
    stored_swaps = swaps | {value for value, input_value in bitcasts_from.items() if input_value in swaps}
    rebased = rebased_words(defs, word_conversions)

    def add(category, line, **metadata):
        results.record(category, unit, function, line, **metadata)

    for number, line in lines:
        code = line.strip()
        definition = ASSIGNMENT.match(line) if code.startswith('%') else None
        value, operation = definition.groups() if definition else ('', code)
        read = LOAD.match(operation) if operation.startswith('load ') else None
        write = STORE.match(code) if code.startswith('store ') else None
        memory = read or write
        if memory:
            data_type = memory[1]
            if write:
                stored_value = write[2]
                if data_type == 'i32':
                    stores.add(stored_value)
            else:
                stored_value = ''
            if data_type == 'ptr':
                add('pointer_mem', number)
            elif operation.startswith('load i64, ptr @orre_guest_base, align '):
                add('scalar_mem_host_base', number)
                add('dynamic_guest_base', number)
            else:
                width = {'i16': 2, 'i32': 4, 'i64': 8, 'float': 4, 'double': 8}[data_type]
                paired = value in loaded_swaps if read else stored_value in stored_swaps
                if paired:
                    add('scalar_mem_swapped', number, 型=data_type)
                elif write and byte_invariant_value(stored_value, data_type, width):
                    add('scalar_mem_byte_invariant', number, 型=data_type)
                else:
                    add('scalar_mem_unpaired', number, 型=data_type)
                alignment = ALIGN.search(code)
                if alignment and int(alignment[1]) < width:
                    add('under_aligned', number, 型=data_type, 整列=int(alignment[1]))
        if value in swaps:
            add('bswap', number)
        if operation.startswith('trunc ') and WIDE_TO_WORD.match(operation):
            add('wide_word', number, 元幅=int(operation.split()[1][1:]))
        if 'inttoptr (' in code:
            round_trips = Counter(POINTER_ROUND_TRIP.findall(code))
            call = operation.startswith(('call ', 'invoke ', 'tail call ', 'musttail call ', 'notail call '))
            address_start = len(code) - len(memory.groups()[-1]) if memory else len(code)
            for literal in INT_LITERAL_POINTER.finditer(code):
                bit_count, address = map(int, literal.groups())
                if bit_count == 64 and (1 << 40) <= address < (1 << 40) + (1 << 32):
                    add('fixed_base_literal', number)
                if bit_count != 32:
                    continue
                if round_trips[literal[0]]:
                    round_trips[literal[0]] -= 1
                    add('literal_roundtrip', number)
                    continue
                pointer_operand = literal.start() >= address_start
                category = 'literal_ptr_memory' if pointer_operand else 'literal_ptr_argument' if call else 'literal_ptr_other'
                add(category, number, 論理値=f'{address & 0xffffffff:08x}')
        if '1073741824' in operation and (ALIAS_GEP.match(operation) or
                ((alias := ALIAS_DISPLACEMENT.match(operation)) and alias[1] in word_conversions)):
            add('alias_address', number)
        if operation[:3] in {'add', 'sub', 'mul', 'shl', 'lsh', 'ash'} and (arithmetic := ARITHMETIC.match(operation)):
            opcode, flags, width, operand, amount = arithmetic.groups()
            for flag in ('nsw', 'nuw'):
                if flag in flags.split():
                    add(flag, number, 幅=int(width))
            if opcode in {'shl', 'lshr', 'ashr'}:
                if is_shift_in_range(amount, int(width), defs):
                    add('shift_proven_range', number, 幅=int(width))
                else:
                    add('shift_constant_outside' if amount.lstrip('-').isdigit() else 'shift_review', number, 幅=int(width))
                product = defs.get(operand, '')
                if opcode in {'lshr', 'ashr'} and width == '32' and (prefix := WORD_MULTIPLY.match(product)):
                    add('multiply_then_shift32', number)
                    signed = opcode == 'ashr'
                    operands = WORD_OPERANDS.match(product, prefix.end())
                    left = operand_range(operands[1], signed, defs) if operands else None
                    right = operand_range(operands[2], signed, defs) if operands else None
                    if left is None or right is None:
                        add('multiply_range_unknown', number)
                    else:
                        corners = [a * b for a in left for b in right]
                        low, high = word_bounds(signed)
                        lower, upper = min(corners), max(corners)
                        category = 'multiply_range_fits_word' if low <= lower <= upper <= high else 'multiply_range_may_exceed_word'
                        add(category, number, 符号付き=signed, 推定値域=[lower, upper])
    swapped_pointer_words = {input_value for value, input_value in swaps_to.items() if value in stores}
    for number, line in lines:
        if 'ptrtoint ptr ' not in line:
            continue
        definition = ASSIGNMENT.match(line)
        if definition and definition[1] in word_conversions:
            category = 'ptr_word_swap_store' if definition[1] in swapped_pointer_words else (
                'ptr_word_rebased' if definition[1] in rebased else 'ptr_word_other')
            add(category, number)


def scan_ir(text, unit, results):
    function = '<module>'
    lines = []
    count = 0
    for number, line in enumerate(text.splitlines(), 1):
        if line.startswith('define '):
            head = FUNCTION.match(line)
            if not head:
                raise ValueError(f'形式を認識できないLLVM IR関数: {unit}:{number}')
            function = head[1].lstrip('@').strip('"')
            count += 1
        elif line.startswith('}') and function != '<module>':
            scan_function(lines, function, unit, results)
            lines = []
            function = '<module>'
        elif function != '<module>' and line.startswith('  '):
            lines.append((number, line))
        elif function == '<module>' and 'inttoptr (' in line and line.startswith('@'):
            scan_function([(number, line)], function, unit, results)
    if lines:
        raise ValueError(f'終端がないLLVM IR関数: {unit}')
    return count


def ir_inventory(directory, stages, game):
    project = 'xd' if game == 'XD' else 'colosseum'
    manifest_path = directory.parents[1] / 'reports' / f'native-ios-{project}-static-audit.json'
    manifest = json.loads(manifest_path.read_text(encoding='utf-8'))
    expected = {row['単位']: row['ソース'] for row in manifest['単位別']}
    if len(expected) != manifest['単位数']:
        raise ValueError(f'静的検査の単位数が単位一覧と一致しません: {game}')
    report = {'想定単位数': len(expected), '取得済みIRの静的検査結果': manifest['集計'], '段階別': {},
              '単位とソースの対応': expected}
    for stage in stages:
        paths = {path.parent.name: path for path in directory.glob(f'*/{stage}.ll')}
        extra = paths.keys() - expected.keys()
        if extra:
            raise ValueError(f'静的検査の一覧に存在しない単位: {game}/{stage}: {", ".join(sorted(extra))}')
        print(f'{game} {stage}: {len(paths)}/{len(expected)} 単位を走査中', file=sys.stderr, flush=True)
        checksum = hashlib.sha256()
        results = Findings()
        byte_count = 0
        definitions = 0
        triples = Counter()
        for unit, path in sorted(paths.items()):
            body = path.read_bytes()
            checksum.update(unit.encode() + b'\0' + hashlib.sha256(body).digest())
            byte_count += len(body)
            text = body.decode('utf-8')
            triple = re.search(r'^target triple = "([^"]+)"', text, re.M)
            if not triple:
                raise ValueError(f'ターゲットが記録されていないIR: {game}/{stage}/{unit}')
            triples[triple[1]] += 1
            definitions += scan_ir(text, unit, results)
        report['段階別'][stage] = {'ファイル数': len(paths), 'バイト数': byte_count, '関数数': definitions,
                                 '集約SHA256': checksum.hexdigest(), 'ターゲット': triples,
                                 'IRがない単位': sorted(expected.keys() - paths.keys()), **results.report()}
    unit = 'port_musyx_dsp'
    arm = directory / unit / 'arm.ll'
    replay = {'単位': unit, '再適用': 'IRなし'}
    if arm.is_file():
        baseline = arm.read_text(encoding='utf-8')
        try:
            built = rewrite_musyx_interpolation(baseline)
        except ValueError as error:
            replay.update(再適用='一致なし', 理由=str(error))
        else:
            before, after = Findings(), Findings()
            scan_ir(baseline, unit, before)
            scan_ir(built, unit, after)
            replay.update(再適用='一致', 再適用前=dict(before.counts), 再適用後=dict(after.counts))
    report['既存XDのDSP補間変換をARM IRへ再適用'] = replay
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--xd-source', type=Path, required=True)
    parser.add_argument('--colosseum-source', type=Path, required=True)
    parser.add_argument('--port-source', type=Path, required=True)
    parser.add_argument('--xd-ir', type=Path, required=True, help='build/native-ios-xd-audit')
    parser.add_argument('--colosseum-ir', type=Path, required=True, help='build/native-ios-colosseum-audit')
    parser.add_argument('--stages', nargs='+', choices=STAGES, default=STAGES)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    pins = json.loads(PINS.read_text(encoding='utf-8'))
    xd = pins['固定コミット']
    port = pins['移植側']['固定コミット']
    colosseum = git(args.port_source, 'show', f'{port}:patches/pkmn-colosseum-base.txt').decode().strip()
    if not re.fullmatch('[0-9a-f]{40}', colosseum):
        raise ValueError('コロシアム固定コミットの形式が不正です')
    output = {'範囲': '固定Gitツリーのソースと既存の静的検査IR。ROM・実行・到達性・実機は未検証。',
              '集計方法': {'ソース': 'コメントと文字列を除いた字面。型解決と条件付きコンパイルを行わない。',
                           'IR': '単位ごとの命令。区分間で重複する。段階間は集計比較のみ。',
                           '詳細': '優先候補は全件。ほかは区分ごとに最大4例と単位別件数。',
                           '証明範囲': '同一関数のSSAに限定する。外部呼出し・別名・値域・到達性は未解決。'},
              '区分': DESCRIPTIONS, 'ソース': {}, 'IR': {}}
    for title, directory, revision in (
            ('XD', args.xd_source, xd), ('コロシアム', args.colosseum_source, colosseum),
            ('共通移植', args.port_source, port)):
        output['ソース'][title] = source_inventory(directory, revision)
    for title, directory in (('XD', args.xd_ir), ('コロシアム', args.colosseum_ir)):
        output['IR'][title] = ir_inventory(directory.resolve(), tuple(dict.fromkeys(args.stages)), title)
    args.output.write_text(json.dumps(output, ensure_ascii=False, indent=2, sort_keys=True) + '\n', encoding='utf-8')


if __name__ == '__main__':
    main()

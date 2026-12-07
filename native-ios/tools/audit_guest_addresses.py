"""固定ソースのアドレス候補と、検証済み生成IRのアドレス使用を集計する。"""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import subprocess

PINS = {
    'xd': '919b71308ac76bf788b5ad8b67c8f7830793eaf1',
    'colosseum': 'c2684d5dfc059603c7cb4c0063a9c383b5de8111',
    'port': '8e2c11e1cfd86ba7ccf0b26bc30808ed4449b316',
}
EXTENSIONS = {'.c', '.cc', '.cp', '.cpp', '.cxx', '.h', '.hh', '.hpp', '.m', '.mm', '.inc', '.s', '.asm',
              '.lcf', '.ld', '.tpl', '.patch'}
UNITS = {'xd': 552, 'colosseum': 1633}
CONVERSION = r'(?:OS|orre_guest_)(?:PhysicalTo(?:Cached|Uncached)|(?:Un)?[Cc]achedToPhysical|CachedToUncached|UncachedToCached|physical|uncached|canonical)'
REGISTER = r'(?:(?i:__(?:AI|CP|DI|DSP|EXI|MEM|MI|PE|PI|SI|VI)Regs?)|GXWGFifo|WGPIPE|OSHWREG|GXFIFO_ADDR|GX_FIFO_(?:U8|U16|U32|F32))'
TOKEN = re.compile(r'(?P<number>(?<![.\w])(?:0[xX][0-9a-fA-F]+|0[bB][01]+|[0-9]+)[uUlL]*(?![.\w]))|'
                   r'(?P<helper>\b' + CONVERSION + r'\b)|(?P<register>\b' + REGISTER + r'\b)')
ERASE = re.compile(r'/\*[\s\S]*?\*/|//[^\n]*|"(?:[^"\\]|\\[\s\S])*"|\'(?:[^\'\\\n]|\\.)*\'')
DIRECT_PTR = re.compile(r'\(\s*(?:(?:\w+|::)\s+)*\w+\s*\*+\s*\)\s*\(*\s*$|'
                        r'(?:reinterpret_cast|static_cast)\s*<[^>]*\*>\s*\(\s*$')
ADDRESS_ARG = re.compile(r'\b' + CONVERSION + r'\s*\(\s*\(*\s*$')
ADDRESS_NAME = re.compile(r'\b(?:[\w]*(?:ADDRESS|ADDR|MEM1|MMIO|REGS|REG_BASE|CACHED|UNCACHED|PHYS|WGPIPE)[\w]*)\b', re.I)
ASM_IMMEDIATE = re.compile(r'\b(?:lis|oris|xoris|andis\.)\s+(?:r?\d+\s*,\s*){1,2}$', re.I)
LITERAL_NEGATION = re.compile(r'(?:^|[=(:,])\s*-\s*$')
DATA_TABLE = re.compile(r'(?:^|/)(?:game/data/|rel/.*/[^/]+_data\.)')
IR_CALL = re.compile(r'\b(?:call|invoke)\b.*?@(?P<name>(?:colo_|orre_(?:xd|gc6e01)_)(?:mmio_(?:read|write)(?P<width>8|16|32)|wgpipe_\w+))\((?P<operand>[^,)]*)')
IR_CONVERSION = re.compile(r'\b(?:call|invoke)\b.*?@(' + CONVERSION + r')\(')
IR_POINTER = re.compile(r'\binttoptr\s*\(?i(?:32|64)\s+(-?\d+)\s+to\b')
IR_MASK = re.compile(r'\b(?:and|or|xor|add|sub)\s+(?:(?:nsw|nuw|disjoint)\s+)*i(?:32|64)\s+(?:%[-.\w$]+|(-?\d+)),\s*(%[-.\w$]+|-?\d+)')
IR_FUNCTION = re.compile(r'^define\b.*?@("[^"]+"|[-.\w$]+)\(')
MASKS = {0x3fffffff, 0x1fffffff, 0x7fffffff, 0xc0000000, 0x40000000, 0x80000000}


def family(value, pointer=False, address_arg=False):
    if 0xcc000000 <= value < 0xcd000000 or 0x0c000000 <= value < 0x0d000000:
        return 'MMIOレジスター候補'
    if 0xc8000000 <= value < 0xcc000000 or pointer and 0x08000000 <= value < 0x0c000000:
        return 'EFB窓候補'
    if 0xc0000000 <= value < 0xc2000000:
        return '非キャッシュMEM1候補'
    if 0x80000000 <= value < 0x82000000:
        return 'キャッシュMEM1候補'
    if value < 0x02000000 and (address_arg or (pointer and value != 0)):
        return '物理MEM1候補'
    if value in MASKS:
        return 'セグメント演算候補'
    return None


def numeric(token):
    token = token.rstrip('uUlL')
    if token.lower().startswith(('0x', '0b')):
        return int(token, 0)
    if token.startswith('0') and len(token) > 1 and all(c in '01234567' for c in token):
        return int(token, 8)
    return int(token)


def format_address(value):
    return f'0x{value:08X}'


def erase_noncode(text):
    return ERASE.sub(lambda m: re.sub(r'[^\n]', ' ', m[0]), text)


def source_rows(source, path, raw, compiled_paths):
    code = erase_noncode(raw)
    suffix = Path(path).suffix.lower()
    assembly = suffix in ('.s', '.asm')
    data_table = DATA_TABLE.search(path) is not None
    for line_no, line in enumerate(code.splitlines(), 1):
        if assembly:
            line = line.split('#', 1)[0]
        if suffix == '.patch' and not line.startswith('+'):
            continue
        for match in TOKEN.finditer(line):
            token = match[0]
            offset = match.start()
            before = line[max(0, offset - 128):offset]
            declaration = suffix in ('.h', '.hh', '.hpp') and line.lstrip().startswith('#')
            value = None
            if match.lastgroup == 'helper':
                kind = 'アドレス変換API'
                disposition = '変換参照'
                reason = '固定アドレスの確定を要しない変換名または宣言'
            elif match.lastgroup == 'register':
                kind = 'MMIOレジスター名'
                disposition = 'レジスター参照'
                reason = '既知のレジスター名または宣言。幅と実行箇所は別途照合'
            else:
                value = numeric(token)
                if value > 0xffffffff:
                    continue
                if before.rstrip().endswith('-') and LITERAL_NEGATION.search(before):
                    value = -value & 0xffffffff
                is_argument = '(' in before and ADDRESS_ARG.search(before) is not None
                is_pointer = '*' in before and DIRECT_PTR.search(before) is not None
                upper_half = value <= 0xffff and ASM_IMMEDIATE.search(before) is not None
                if upper_half:
                    value <<= 16
                kind = family(value, is_pointer, is_argument)
                if not kind:
                    continue
                if re.search(r'^\s*#\s*define\s+L2CR_\w+\s+', before):
                    disposition = 'アドレス以外'
                    reason = 'CPUのL2制御レジスターに渡すビットフィールド定義'
                elif data_table and not is_argument:
                    disposition = 'データ表の値'
                    reason = 'データ定義にある整数またはポインター初期値。アクセスの証拠は別途照合'
                elif is_argument or is_pointer:
                    disposition = '明示的なアドレス式'
                    reason = '変換APIの引数' if is_argument else 'ポインター型への型変換'
                elif upper_half:
                    disposition = '上位即値候補'
                    reason = 'PowerPCの上位16ビット命令。下位即値と用途は未確定'
                elif declaration and ADDRESS_NAME.search(before):
                    disposition = 'アドレス定義候補'
                    reason = 'アドレス用途を示す名前のマクロ定義'
                else:
                    disposition = '用途未確定'
                    reason = '値域のみが一致。データ、フラグまたはアドレス式の可能性'
            row = {'固定ソース': source, 'ファイル': path, '行': line_no, '列': offset + 1, '分類': kind,
                   '扱い': disposition, '根拠': reason}
            if compiled_paths is not None:
                row['生成IRの元単位に同名のパス'] = path in compiled_paths
            if value is not None:
                row['値'] = format_address(value)
            else:
                row['識別子'] = token
            yield row


def pinned_files(repository, commit):
    command = ['git', '-C', str(repository)]
    entries = subprocess.check_output([*command, 'ls-tree', '-rz', commit])
    selected = []
    for entry in entries.split(b'\0'):
        if entry:
            identity, path = entry.split(b'\t', 1)
            mode, kind, digest = identity.split()
            path = path.decode()
            if mode.startswith(b'100') and kind == b'blob' and Path(path).suffix.lower() in EXTENSIONS:
                selected.append((path, digest))
    if not selected:
        raise ValueError(f'固定ソースが見つかりません: {commit}')
    # Gitオブジェクトから読み、作業コピーの変更や未追跡ファイルを含めない。
    with subprocess.Popen([*command, 'cat-file', '--batch'], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as git:
        for path, digest in selected:
            git.stdin.write(digest + b'\n')
            git.stdin.flush()
            header = git.stdout.readline().split()
            if len(header) != 3 or header[:2] != [digest, b'blob']:
                raise ValueError(f'固定オブジェクトが見つかりません: {path}')
            data = git.stdout.read(int(header[2]))
            if git.stdout.read(1) != b'\n':
                raise ValueError(f'固定オブジェクトの読取りが中断されました: {path}')
            yield path, data.decode('utf-8', errors='replace')
        git.stdin.close()
        if git.wait():
            raise ValueError(f'固定ソースを読み取れません: {commit}')


def ir_rows(unit, ir):
    function = None
    for line_no, line in enumerate(ir.splitlines(), 1):
        if match := IR_FUNCTION.match(line):
            function = match[1].strip('"')
        elif line == '}':
            function = None
        if not any(token in line for token in ('@', 'inttoptr', 'and ', 'or ', 'xor ', 'add ', 'sub ')):
            continue
        line = line.partition(';')[0]
        if line.startswith(('declare ', 'define ')):
            continue
        for match in IR_CALL.finditer(line):
            name, width, operand = match.group('name', 'width', 'operand')
            row = {'分類': 'MMIOヘルパー', '識別子': name, '根拠': '変換後IRの直接呼出し'}
            if 'wgpipe_' in name:
                row.update(扱い='GX書込ヘルパー', 値='0xCC008000')
                if bits := re.search(r'_i(8|16|32)$', name):
                    row['幅'] = int(bits[1])
            else:
                integer = re.fullmatch(r'i32 (?:noundef )?(-?\d+)', operand.strip())
                row.update(扱い='固定MMIOヘルパー' if integer else '動的MMIOヘルパー', 幅=int(width))
                if integer:
                    row['値'] = format_address(int(integer[1]) & 0xffffffff)
            yield {'単位': unit, '関数': function, 'IR行': line_no, **row}
        for match in IR_CONVERSION.finditer(line):
            yield {'単位': unit, '関数': function, 'IR行': line_no, '分類': 'アドレス変換API', '識別子': match[1],
                   '扱い': '変換呼出し', '根拠': '変換後IRで残った明示呼出し'}
        for match in IR_POINTER.finditer(line):
            integer = int(match[1])
            if integer == 0 or not -0x80000000 <= integer <= 0xffffffff:
                continue
            value = integer & 0xffffffff
            if kind := family(value, pointer=True):
                direct_access = re.search(r'\b(?:load|store)\b[^,]+,\s*ptr\s*$', line[:match.start()])
                yield {'単位': unit, '関数': function, 'IR行': line_no, '分類': kind, '値': format_address(value),
                       '扱い': '固定ロード・ストア' if direct_access else '固定ポインター',
                       '根拠': 'アクセス先にinttoptrの直接即値' if direct_access else 'inttoptrの直接即値。ロードやストアとの対応は未確定'}
        if function:
            for match in IR_MASK.finditer(line):
                for operand in match.groups():
                    if operand and not operand.startswith('%') and (int(operand) & 0xffffffff) in MASKS:
                        yield {'単位': unit, '関数': function, 'IR行': line_no, '分類': 'セグメント演算候補',
                               '値': format_address(int(operand) & 0xffffffff), '扱い': '用途未確定',
                               '根拠': '整数演算の定数。ポインターへのデータフローは未照合'}


def audit_ir(title, root):
    build = root / 'build'
    manifest = build / f'native-ios-{title}-link-prepared' / 'manifest.json'
    report = root / 'reports' / f'native-ios-{title}-static-audit.json'
    manifest_data = manifest.read_bytes()
    report_data = report.read_bytes()
    records = json.loads(manifest_data)['単位別']
    unit_report = {row['単位']: row['ソース'] for row in json.loads(report_data)['単位別']}
    if len(records) != UNITS[title] or len(unit_report) != UNITS[title] or {row['単位'] for row in records} != unit_report.keys():
        raise ValueError(f'{title}の生成マニフェストと単位報告が一致しません')
    original = (build / f'native-ios-{title}-audit').resolve()
    rows = []
    for row in records:
        unit = row['単位']
        path = (original / unit / 'ios.ll').resolve()
        if path.parent.parent != original:
            raise ValueError(f'不正なIRパスです: {unit}')
        data = path.read_bytes()
        if hashlib.sha256(data).hexdigest() != row['元IRのSHA256']:
            raise ValueError(f'元IRのSHA256が一致しません: {unit}')
        rows.extend(ir_rows(unit, data.decode('utf-8')))
    paths = {'src/' + value for value in unit_report.values()}
    for row in rows:
        row['単位のソース名'] = unit_report[row['単位']]
    return rows, paths, {'単位数': len(records), '元IRのSHA256照合': True,
                         'マニフェストSHA256': hashlib.sha256(manifest_data).hexdigest(),
                         '単位報告SHA256': hashlib.sha256(report_data).hexdigest()}


def summarize(rows):
    summary = {'合計': len(rows), '分類': dict(Counter(row['分類'] for row in rows)),
               '扱い': dict(Counter(row['扱い'] for row in rows))}
    callsites = Counter((row['識別子'], row.get('値')) for row in rows if row['分類'] == 'MMIOヘルパー')
    if callsites:
        summary['MMIO呼出し内訳'] = [{'ヘルパー': name, 'アドレス': address, '呼出し箇所': count}
                                for (name, address), count in sorted(callsites.items(), key=lambda item: str(item[0]))]
    return summary


def audit_xd_bindings(root, prepared_sha):
    directory = root / 'build/native-ios-xd-bindings'
    data = (directory / 'manifest.json').read_bytes()
    plan = json.loads(data)
    if plan['入力マニフェストSHA256'] != prepared_sha:
        raise ValueError('XD接続と生成マニフェストのSHA256が一致しません')
    rows, ir_hashes = [], {}
    hashes = plan['置換ハッシュ']
    if len(hashes) != len(plan['置換単位']) or hashes.keys() != set(plan['置換単位']):
        raise ValueError('XD接続の置換単位とハッシュが一致しません')
    for unit, expected in sorted(hashes.items()):
        path = (directory / (unit + '.ll')).resolve()
        if path.parent != directory.resolve():
            raise ValueError(f'不正な接続IRパスです: {unit}')
        ir = path.read_bytes()
        if hashlib.sha256(path.with_suffix('.o').read_bytes()).hexdigest() != expected:
            raise ValueError(f'XD接続後オブジェクトのSHA256が一致しません: {unit}')
        ir_hashes[unit] = hashlib.sha256(ir).hexdigest()
        rows.extend(row for row in ir_rows(unit, ir.decode('utf-8')) if row['分類'] == 'MMIOヘルパー')
    return {'置換単位数': len(hashes), '生成マニフェストのSHA256照合': True,
            '置換オブジェクトのSHA256照合': True, '置換IRの今回のSHA256': ir_hashes,
            '接続マニフェストSHA256': hashlib.sha256(data).hexdigest(), **summarize(rows), '行': rows}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for source in PINS:
        parser.add_argument('--' + source, required=True, type=Path)
    for title in UNITS:
        parser.add_argument('--' + title + '-compiled', type=Path)
    parser.add_argument('--xd-bindings', action='store_true', help='XDの置換IRのMMIO直接呼出しも集計')
    parser.add_argument('--output', required=True, type=Path)
    args = parser.parse_args()
    output = {'固定コミット': PINS, '走査範囲': '固定Gitツリーの全ディレクトリー',
              '対象拡張子': sorted(EXTENSIONS), 'ソース': {}, '生成IR': {},
              '限界': ['C/C++とアセンブリーの字句走査。前処理条件の判定、関数間の値伝播、全物理アドレスの特定は含まない',
                     '同名パスはコンパイル済み単位との照合であり、ソース行の採用や実行を示さない',
                     '元生成IRの静的検査。XD接続後は指定の置換IRのみ。動的ポインターの到達性と端末上の挙動は含まない']}
    compiled_paths = {}
    for title in UNITS:
        if root := getattr(args, title + '_compiled'):
            rows, compiled_paths[title], provenance = audit_ir(title, root)
            output['生成IR'][title] = {**provenance, **summarize(rows), '行': rows}
    if args.xd_bindings:
        if not args.xd_compiled:
            parser.error('--xd-bindings には --xd-compiled が必要です')
        output['生成IR']['xd-bindings'] = audit_xd_bindings(
            args.xd_compiled, output['生成IR']['xd']['マニフェストSHA256'])
    for source, pin in PINS.items():
        rows, count = [], 0
        for path, raw in pinned_files(getattr(args, source), pin):
            count += 1
            rows.extend(source_rows(source, path, raw, compiled_paths.get(source)))
        output['ソース'][source] = {'ファイル数': count, **summarize(rows), '行': rows}
    args.output.write_text(json.dumps(output, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    console = {key: {name: {k: v for k, v in report.items() if k not in ('行', '置換IRの今回のSHA256')}
                     for name, report in output[key].items()} for key in ('ソース', '生成IR')}
    print(json.dumps(console, ensure_ascii=False, indent=2))


if __name__ == '__main__':
    main()

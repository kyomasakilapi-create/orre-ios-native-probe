"""変換後の追加データをゲスト領域へ割り当てる。コード・データの実行時生成は行わない。

入力は固定版befixのpacked big-endian出力に限定し、未対応の初期値は停止する。
生成するゲーム由来のバイト列・登録コードはローカルbuild内だけに保存する。
"""
from dataclasses import dataclass
import hashlib
import json
import re
import struct

BASE = 0x10000000
LIMIT = 0x01000000
FUNCTION_BASE = 0x12000000
NAME = r'(?:"[^"\n]+"|[-\w.$]+)'


def split_top(text):
    result, start, depth, quoted = [], 0, [], False
    for i, char in enumerate(text):
        if char == '"': quoted = not quoted
        if quoted: continue
        if char in '([{<': depth.append(char)
        elif char in ')]}>':
            if not depth: raise ValueError('初期値の括弧が不正です')
            depth.pop()
        elif char == ',' and not depth:
            result.append(text[start:i].strip()); start = i + 1
    if depth or quoted: raise ValueError('初期値の括弧または引用符が閉じていません')
    result.append(text[start:].strip())
    return result


def symbol(value): return value.strip('"')


def replace_symbols(text, mapping):
    if not mapping: return text
    pattern = re.compile('@(' + '|'.join(re.escape(n) for n in sorted(mapping, key=len, reverse=True)) + r')(?![-\w.$])')
    return pattern.sub(lambda m: '@' + mapping[m[1]], text)


def decode_bytes(value):
    if not value.startswith('c"') or not value.endswith('"'):
        raise ValueError('未知のLLVMバイト列です')
    value = value[2:-1]; result = bytearray(); i = 0
    while i < len(value):
        if value.startswith('\\\\', i):
            result.append(ord('\\')); i += 2
        elif value[i] == '\\':
            if not re.match(r'^[0-9a-fA-F]{2}$', value[i + 1:i + 3]):
                raise ValueError('LLVMのバイトエスケープが不正です')
            result.append(int(value[i + 1:i + 3], 16)); i += 3
        else:
            if ord(value[i]) > 127: raise ValueError('LLVM初期値に非ASCIIの生文字があります')
            result.append(ord(value[i])); i += 1
    return bytes(result)


def packed_bytes(line):
    # LLVMがバイト配列定数をそのまま残した場合も、バイト順の変換は不要。
    plain = re.fullmatch(r'@' + NAME + r' = private (?:unnamed_addr )?constant \[(\d+) x i8\] '
                         r'(c"[^"]*"|zeroinitializer), align (\d+)', line)
    if plain:
        size, alignment = int(plain[1]), int(plain[3])
        if size > LIMIT or not 1 <= alignment <= 4096 or alignment & (alignment - 1):
            raise ValueError('追加バイト配列のサイズまたはアラインメントが不正です')
        data = bytes(size) if plain[2] == 'zeroinitializer' else decode_bytes(plain[2])
        if len(data) != size:
            raise ValueError('追加バイト配列のバイト数が一致しません')
        return data, alignment
    match = re.search(r'\b(?:global|constant) (<\{.*)', line)
    if not match: raise ValueError('未対応の追加データ定義です')
    # packed型の終端と、初期値の終端を引用文字列に左右されずに探す。
    text = match[1]
    type_end = text.find('}>')
    if type_end < 0: raise ValueError('packed型が閉じていません')
    types = split_top(text[2:type_end])
    rest = text[type_end + 2:].strip()
    if not rest.startswith('<{'): raise ValueError('packed初期値がありません')
    quoted = False; end = None
    for i in range(2, len(rest) - 1):
        if rest[i] == '"': quoted = not quoted
        if not quoted and rest[i:i + 2] == '}>': end = i; break
    if end is None: raise ValueError('packed初期値が閉じていません')
    values = split_top(rest[2:end]); result = bytearray()
    if len(types) != len(values): raise ValueError('packed型と初期値のフィールド数が違います')
    for typ, value in zip(types, values):
        if not value.startswith(typ + ' '): raise ValueError('packed初期値の型が違います')
        init = value[len(typ):].strip()
        count = re.fullmatch(r'\[(\d+) x i8\]', typ)
        if count:
            size = int(count[1])
            if size > LIMIT: raise ValueError('追加データの初期値が大きすぎます')
            data = bytes(size) if init == 'zeroinitializer' else decode_bytes(init)
            if len(data) != size: raise ValueError('追加データのバイト数が一致しません')
            result.extend(data)
        elif typ == 'i32' and init == '0':
            result.extend(bytes(4))  # 32bitゲストポインターの再配置先。
        else: raise ValueError('未知のpackedフィールドです: ' + value[:100])
    align = re.search(r'\balign (\d+)', rest[end + 2:])
    alignment = int(align[1]) if align else 4
    if alignment < 1 or alignment > 4096 or alignment & (alignment - 1):
        raise ValueError('追加データのアラインメントが不正です')
    return bytes(result), alignment


@dataclass
class Entry:
    address: int
    data: bytes
    alignment: int
    owner: str


NATIVE_DESTRUCTOR = r'_ZN[\w$]+D[012]Ev'


class ExtraPool:
    def __init__(self):
        self.blob = bytearray()
        self.entries = {}
        self.modules = {}
        self.functions = {}  # (単位, 元の名前) -> (ゲストID, ネイティブの公開名)
        self.constructors = []
        self.relocations = []
        self.function_references = {}

    def collect(self, unit, text, known, *, known_functions=None):
        if unit in self.modules: raise ValueError('単位の重複です: ' + unit)
        module = {'text': text, 'known': known, 'known_functions': known_functions or {},
                  'data': {}, 'removed': set(), 'aliases': set(), 'ctors': [], 'renames': {}}
        self.modules[unit] = module
        for line in text.splitlines():
            if not line.startswith('@') or line.startswith('@llvm.') or ' = external ' in line: continue
            match = re.match(r'^@(' + NAME + r') = (.*)', line)
            if not match: raise ValueError('グローバル定義を解析できません')
            raw_name, definition = match.groups(); name = symbol(raw_name)
            if ' alias ' in ' ' + definition:
                if not re.search(r'\balias .+\(.*\), ptr @' + NAME + r'$', definition):
                    raise ValueError('関数以外のaliasは未対応です: ' + name)
                module['aliases'].add(name); continue
            module['removed'].add(raw_name)
            if 'section "colo_fixups"' in line:
                self.relocations.append((unit, line)); continue
            if 'section "colo_ctors"' in line:
                ctor = re.search(r'constant ptr @(' + NAME + r'), section', line)
                if not ctor: raise ValueError('初期化関数の登録形式が不明です')
                native = 'orre_ctor_' + hashlib.sha256((unit + ':' + name).encode()).hexdigest()[:24]
                module['ctors'].append((native, ctor[1])); self.constructors.append(native); continue
            data, align = packed_bytes(line)
            local = bool(re.match(r'(?:private|internal)\b', definition))
            key = (unit, name) if local else ('', name)
            if key in self.entries:
                entry = self.entries[key]
                if entry.data != data or entry.alignment != align or not re.search(r'\b(?:linkonce_odr|weak_odr)\b', definition):
                    raise ValueError('共有追加データの定義が衝突しました: ' + name)
            else:
                offset = (len(self.blob) + align - 1) & -align
                if offset + max(1, len(data)) > LIMIT: raise ValueError('追加データ領域の上限を超えました')
                self.blob.extend(bytes(offset - len(self.blob))); self.blob.extend(data or b'\0')
                entry = Entry(BASE + offset, data, align, unit); self.entries[key] = entry
            module['data'][name] = entry

    def address(self, unit, raw_name, reference=None):
        name = symbol(raw_name); module = self.modules[unit]
        if name in module['data']: return module['data'][name].address
        if ('', name) in self.entries: return self.entries['', name].address
        # Itanium ABIのD0/D1/D2には別々の呼出し先がある。PPC側の単一アドレスでは区別できない。
        if name in module['known'] and not re.fullmatch(NATIVE_DESTRUCTOR, name):
            address = module['known'][name]
            if reference and module['known_functions'].get(name) == address:
                self.function_references.setdefault(reference, set()).add((address, unit, name))
            return address
        key = (unit, name)
        if key not in self.functions:
            # 原作アドレスを持たない関数は、独自IDと明示的な関数表で扱う。数値0で穴埋めしない。
            identifier = FUNCTION_BASE + len(self.functions) * 4
            if identifier >= FUNCTION_BASE + 0x100000: raise ValueError('追加関数IDが上限を超えました')
            definition = re.search(r'^define (.*?)@' + re.escape(raw_name) + r'\(', module['text'], re.M)
            if definition is None and not re.search(r'^(?:declare .*?@' + re.escape(raw_name) + r'\(|@' + re.escape(raw_name) + r' = .*?\balias .+\()', module['text'], re.M):
                raise ValueError('原作アドレスも関数宣言もない初期ポインターです: ' + name)
            if definition and re.search(r'\b(?:internal|private)\b', definition[1]):
                native = 'orre_local_' + hashlib.sha256((unit + ':' + name).encode()).hexdigest()[:24]
                module['renames'][raw_name] = native
            else:
                # 未提供の外部関数も、登録Cのリンク時に未解決として残す。
                native = name
            self.functions[key] = (identifier, native)
        address = self.functions[key][0]
        if reference:
            self.function_references.setdefault(reference, set()).add((address, unit, name))
        return address

    def finalize(self):
        for unit, line in self.relocations:
            match = re.search(r'\{ ptr getelementptr \(i8, ptr @(' + NAME + r'), i32 (\d+)\), ptr @(' + NAME + r') \}, section', line)
            if not match: raise ValueError('未対応のポインター初期値です: ' + line[:150])
            slot, offset, target = match.groups(); entry = self.modules[unit]['data'].get(symbol(slot)); offset = int(offset)
            if entry is None or offset + 4 > len(entry.data): raise ValueError('再配置先が追加データの範囲外です')
            if entry.owner != unit: continue  # 共有ODR初期値もリンク順の最初の定義を選ぶ。
            value = self.address(unit, target, '追加データ再配置')
            if not 0 <= value <= 0xffffffff: raise ValueError('32bitに収まらないポインター初期値です')
            at = entry.address - BASE + offset
            self.blob[at:at + 4] = struct.pack('>I', value)

    def prepare(self, unit):
        module = self.modules[unit]; lines = []; references = {}
        function_names = set(re.findall(r'^(?:define|declare) [^\n]*?@(' + NAME + r')\(', module['text'], re.M))
        function_names.update(module['aliases'])
        function_values = {}
        token = re.compile('@(' + NAME + ')')
        inside = False
        # 初期値の再配置だけでなく、命令中で取得する関数アドレスも32bitの論理IDにする。
        # 先に全体を調べ、後方参照や、値を取られる前に定義された内部関数も公開名へ変換する。
        for line in module['text'].splitlines():
            if line.startswith('define '): inside = True; continue
            if line == '}': inside = False; continue
            if not inside: continue
            for match in token.finditer(line):
                name = match[1]
                if name in function_names and not line[match.end():].startswith('('):
                    function_values[name] = self.address(unit, name, 'IRのポインター値')
        inside = False
        for line in module['text'].splitlines():
            if line.startswith('define '): inside = True
            elif line == '}': inside = False
            elif inside and function_values:
                source_line = line
                def logical_function(match):
                    name = match[1]
                    if name not in function_values or source_line[match.end():].startswith('('): return match[0]
                    return 'inttoptr (i32 ' + str(function_values[name]) + ' to ptr)'
                line = token.sub(logical_function, line)
            match = re.match(r'^@(' + NAME + r') = ', line)
            if match and match[1] in module['removed']: continue
            if match and ' = external ' in line:
                name = symbol(match[1])
                if ('', name) in self.entries: references[name] = self.entries['', name].address
            if line.startswith(('@llvm.used =', '@llvm.compiler.used =')):
                used = re.match(r'^(@llvm\.(?:compiler\.)?used) = appending global \[\d+ x ptr\] \[(.*)\], section "llvm.metadata"$', line)
                if not used: raise ValueError('未対応のLLVM usedテーブルです')
                values = [v for v in split_top(used[2]) if not any(v == 'ptr @' + n for n in module['removed'])]
                if not values: continue
                line = f'{used[1]} = appending global [{len(values)} x ptr] [' + ', '.join(values) + '], section "llvm.metadata"'
            # 登録表から参照する、原作アドレスのない内部関数だけ公開名へ移す。
            if line.startswith('define ') and any('@' + name + '(' in line for name in module['renames']):
                line = re.sub(r'^define (?:internal|private) ', 'define hidden ', line)
            lines.append(replace_symbols(line, module['renames']))
        for name in module['data']:
            lines.append('@' + name + ' = external global i8')
        for native, original in module['ctors']:
            if not re.search(r'^define .*?void @' + re.escape(original) + r'\(\)', module['text'], re.M):
                raise ValueError('初期化関数のシグネチャーがvoid()ではありません')
            target = module['renames'].get(original, original)
            lines.extend([f'define hidden void @{native}() {{', 'entry:', f'  call void @{target}()', '  ret void', '}'])
        addresses = {**references, **{name: entry.address for name, entry in module['data'].items()}}
        return '\n'.join(lines) + '\n', addresses, module['aliases']

    def registry_c(self, function_signatures=None):
        lines = ['/* ビルド時に生成。追加関数のID対応と初期化順を保持する。アドレスを取るだけの宣言。 */',
                 '#include "extra_image.h"',
                 '#ifdef __APPLE__', '#define ORRE_LABEL(n) "_" n', '#else', '#define ORRE_LABEL(n) n', '#endif',
                 ]
        natives = sorted({native for _, native in self.functions.values()} | set(self.constructors))
        for name in natives:
            if not re.fullmatch(r'[-\w.$]+', name): raise ValueError('C登録表に未対応のネイティブ名があります')
            encoded = hashlib.sha256(name.encode()).hexdigest()[:24]
            lines.append(f'extern void f_{encoded}(void) __asm__(ORRE_LABEL("{name}"));')
        lines.append('const OrreExtraFunction orre_extra_functions[] = {')
        for key, (identifier, name) in self.functions.items():
            encoded = hashlib.sha256(name.encode()).hexdigest()[:24]
            words = function_signatures.get(key) if function_signatures else None
            lines.append(f'  {{ UINT32_C({identifier}), f_{encoded}, {json.dumps(words) if words else "NULL"} }},')
        lines.extend(['  { 0, NULL, NULL }', '};', 'void (*const orre_extra_ctors[])(void) = {'])
        for name in self.constructors:
            encoded = hashlib.sha256(name.encode()).hexdigest()[:24]; lines.append(f'  f_{encoded},')
        lines.extend(['  NULL', '};'])
        lines.append('static const unsigned char extra_bytes[] = {')
        for offset in range(0, len(self.blob), 24):
            lines.append('  ' + ','.join(str(value) for value in self.blob[offset:offset + 24]) + ',')
        if not self.blob: lines.append('  0')
        lines.extend(['};', 'const OrreExtraImage orre_compiled_extra = {',
                      f'  UINT32_C({BASE}), extra_bytes, {len(self.blob)},',
                      f'  orre_extra_functions, {len(self.functions)}, orre_extra_ctors, {len(self.constructors)}', '};'])
        return '\n'.join(lines) + '\n'

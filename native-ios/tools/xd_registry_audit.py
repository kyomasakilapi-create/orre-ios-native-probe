"""固定版XDのDOL・追加関数・RELの間接呼出しを同じ集計で検査する。"""
from collections import Counter, defaultdict
import json
import re

from extra_data import split_top
from function_providers import NAME
from symbol_bindings import parse_signature, word_signature


CODE = re.compile(r'^([^\s=]+) = \.(?:text|init):0x([0-9a-fA-F]+); // [^\n]*\btype:function\b', re.M)
EXTRA = re.compile(r'\s*\{ UINT32_C\((\d+)\), f_[0-9a-f]+, (NULL|"[^"\\]*") \},\s*')
CALLBACK_ARGUMENTS = {'GSthreadCreate': ((5, 'entry'),),
                      'PortGSthread_Create': ((1, 'entry'), (2, 'exit')),
                      'floorCreateThread': ((3, 'entry'),),
                      'fightFloorLoopValidFightTrainer': ((1, 'callback'),)}
CALL = re.compile(r'\bcall (?:\w+ )*@(' + '|'.join(CALLBACK_ARGUMENTS) + r')\((.*)\)(?: #\d+)?$')
SSA = r'%[-\w.$]+'
BASE = re.compile(rf'  ({SSA}) = load i64, ptr @orre_guest_base, align 8$')
ADD = re.compile(rf'  ({SSA}) = add i64 ({SSA}), (\d+)$')
POINTER = re.compile(rf'  ({SSA}) = inttoptr i64 ({SSA}) to ptr$')
WORD_POINTER = re.compile(r'inttoptr \(i32 (-?\d+) to ptr\)$')


def retail_code(text):
    """元のシンボル表の同一アドレスに属する全関数名を保つ。"""
    addresses = defaultdict(set)
    for match in CODE.finditer(text):
        address = int(match[2], 16)
        if address & 3 or not 0x80003100 <= address < 0x81800000:
            raise ValueError('固定版のDOL関数アドレスの範囲が一致しません')
        addresses[address].add(match[1])
    return addresses


def verified_entry(raw_ir, final_signature, address, code):
    """固定変換器の `main` → `colo_game_main` だけを元の番地に戻す。"""
    headers = [line for line in raw_ir.splitlines() if line.startswith('define ') and '@main(' in line]
    if code.get(address) != {'main'} or len(headers) != 1 or parse_signature(headers[0])[1] != final_signature:
        raise ValueError('固定変換器で改名したDOL入口のアドレスまたは型が一致しません')
    return address, 'colo_game_main'


def generated_wrappers(bindings, wrappers, functions, retail, registered):
    """既存のABI検証付き接続のうち、固有のDOLアドレスを持つ提供元だけを追加する。"""
    definitions = {}
    for wrapper in wrappers:
        name, signature = parse_signature(wrapper.splitlines()[0])
        if name in definitions:
            raise ValueError('型付き接続のネイティブ定義が重複しています: ' + name)
        definitions[name] = signature
    candidates = defaultdict(set)
    for binding in bindings:
        original = binding['元の名前']
        address = functions.get(original)
        public = binding.get('新しい名前', original)
        if address not in registered and original in retail.get(address, ()) and public in definitions:
            candidates[address].add(public)
    return {address: (name, definitions[name]) for address, names in candidates.items()
            if len(names) == 1 for name in names}


def synthetic_entries(path):
    result = {}
    with path.open(encoding='utf-8') as stream:
        for line in stream:
            if line.startswith('void (*const orre_extra_ctors'):
                break
            if not (match := EXTRA.fullmatch(line)):
                continue
            address = int(match[1])
            if address in result or address & 3 or not 0x12000000 <= address < 0x12100000:
                raise ValueError('追加関数のIDまたは重複が不正です')
            result[address] = None if match[2] == 'NULL' else json.loads(match[2])
    return result


def coroutine_targets(texts):
    """元の単語定数か変換器のゲスト基点から証明できる入口・終了先を取得する。"""
    for unit, text in texts.items():
        bases, additions, pointers = set(), {}, {}
        function = None
        for number, line in enumerate(text.splitlines(), 1):
            if line.startswith('define '):
                function = NAME.search(line)[1].strip('"')
                bases.clear()
                additions.clear()
                pointers.clear()
            elif line == '}':
                function = None
            elif not function:
                continue
            elif match := BASE.fullmatch(line):
                bases.add(match[1])
            elif (match := ADD.fullmatch(line)) and match[2] in bases:
                additions[match[1]] = int(match[3])
            elif (match := POINTER.fullmatch(line)) and match[2] in additions:
                pointers[match[1]] = additions[match[2]]
            elif match := CALL.search(line):
                arguments = split_top(match[2])
                for index, role in CALLBACK_ARGUMENTS[match[1]]:
                    if len(arguments) <= index:
                        raise ValueError('GSスレッド登録の引数数が一致しません')
                    argument = arguments[index]
                    value = argument.split()[-1]
                    literal = WORD_POINTER.search(argument)
                    address = (int(literal[1]) & 0xffffffff) if literal else 0 if value == 'null' else pointers.get(value)
                    yield {'単位': unit, '呼出元': function, 'API': match[1], '行': number,
                           '役割': role, 'アドレス': address}


def word_gap(signature):
    if signature is None:
        return '可変引数・集約型・未対応の呼出規約'
    if len(signature.arguments) > 8:
        return '引数が8語を超える'
    scalars = (signature.result, *signature.arguments)
    if any(item.kind in ('float', 'double') for item in scalars):
        return '浮動小数点レジスターが必要'
    if any(item.kind == 'i64' for item in scalars):
        return '64ビット整数が必要'
    if signature.result.kind in ('i1', 'i8', 'i16'):
        return '32ビット未満の整数戻り値'
    return '未対応の整数型または拡張属性'


def registry_coverage(config, sources, texts, retail, selected, ambiguous, synthetic, refs):
    words = {address: word_signature(signature) for address, (_, signature) in selected.items()}
    combined = words | synthetic

    def status(address, role=None):
        if address is None:
            return '実行時の値'
        if address == 0 and role == 'exit':
            return '終了関数なし'
        if address in combined:
            return 'ワードABIあり' if combined[address] else 'ワードABIなし'
        return '曖昧なネイティブ提供元' if address in ambiguous else '登録なし'

    groups = {}
    for label, entries in refs.items():
        by_address = defaultdict(set)
        for address, unit, name in entries:
            by_address[address].add((unit, name))
        groups[label] = {'アドレス数': len(by_address), '内訳': dict(Counter(map(status, by_address))),
                         '登録なし': [{'アドレス': address, '理由': status(address), '参照元': sorted(uses)}
                                      for address, uses in sorted(by_address.items()) if address not in combined]}

    coroutines = list(coroutine_targets(texts))
    for call in coroutines:
        call['状態'] = status(call['アドレス'], call['役割'])
    dol_missing = sorted(retail.keys() - selected.keys() - ambiguous)
    word_gaps = Counter(word_gap(signature) for address, (_, signature) in selected.items() if words[address] is None)
    return {
        '版': config.name, '対象の生成単位数': len(texts),
        'DOL': {'原作関数アドレス数': len(retail), '登録数': len(selected),
                'ワードABIなし': sum(word_gaps.values()), 'ワードABIなしの内訳': dict(word_gaps),
                '曖昧な番地': sorted(ambiguous), '提供元未確認の番地': dol_missing,
                'シンボル表外の登録': sorted(selected.keys() - retail.keys())},
        '追加関数': {'登録数': len(synthetic), 'ワードABIなし': sum(value is None for value in synthetic.values())},
        'REL': {'固定マニフェストの原本照合行': sum(line.rstrip().endswith('.rel') for line in
                                                (config / 'build.sha1').read_text(encoding='utf-8').splitlines()),
                '固定マニフェストの追加シンボル表': sorted(str(path.relative_to(config)) for path in
                                                 config.glob('**/symbols.txt') if path != config / 'symbols.txt'),
                'AOT単位数': sum(source.startswith('rel/') for source in sources.values()),
                'ディスク上の実体・到達可能性': 'この検査では未確認'},
        '関数ポインター参照': groups,
        'GSスレッド登録': {'内訳': dict(Counter(call['状態'] for call in coroutines)), '呼出し': coroutines},
    }


def require_retail_coverage(report):
    if any(group['登録なし'] for group in report['関数ポインター参照'].values()):
        raise ValueError('証明済みの関数ポインターが登録表にありません')
    supported = ('ワードABIあり', '終了関数なし', '実行時の値')
    if any(call['状態'] not in supported and call['役割'] in ('entry', 'exit')
           for call in report['GSスレッド登録']['呼出し']):
        raise ValueError('GSスレッドの固定入口または終了先を型付きで呼び出せません')

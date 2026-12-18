"""Connect the remaining fixed GC6E01 scene and menu callbacks."""
from collections import Counter
import hashlib
import re
import subprocess

from colosseum_g1_aliases import abi
from extra_data import split_top
from symbol_bindings import parse_signature


# Extra ID, DOL address, callback name, registration unit and function,
# argument index and use count. Each entry's consumer is checked separately.
SLOTS = {
    0x12000000: (0x80023274, 'cbForgetWazaSelect__FP7PokemonUsl__c2213',
                 'game_gs_title_candidate_80022834', 'evolutionWazaLearn__c2186', 4, 1),
    0x12000004: (0x80025F74, 'wmapCaptureDone__c2117',
                 'game_gs_title_80023DA8', 'GSgfxBeginBackFBCapture__c1994', 1, 1),
    0x12000018: (0x801129CC, 'floorResolveEntryPosition__c63',
                 'game_floor', 'fn_800FF3C0', 2, 1),
    0x1200001C: (0x80113B84, '_floorInitialize__FUi14FloorEnterMode__c868',
                 'game_floor', 'fn_800FF3C0__c184', 2, 1),
    0x12000020: (0x80113A0C, '_floorUpdate__FUi14FloorEnterMode__c764',
                 'game_floor', 'fn_800FF2A0__c282', 2, 2),
    0x12000060: (0x801DE654, 'sequenceAnimEndCallback__c317',
                 'game_sequence_candidate_801DD45C', 'GSmodelSetAnimEndedCallback', 1, 1),
}

# The word parameters used by the providers are the low 32 bits of the
# logical pointers carried in the guest. The consuming APIs use narrow
# returns for capture completion and move selection.
ABI_AND_CALL = {
    'cbForgetWazaSelect__FP7PokemonUsl': ('i32 i32 i32', 'signext-i8 ptr i32 i32',
        '%guest = ptrtoint ptr %a0 to i32\n  %result = call i32 @{target}(i32 %guest, i32 %a1)\n'
        '  %byte = trunc i32 %result to i8\n  ret i8 %byte'),
    'wmapCaptureDone': ('i32', 'zeroext-i8 ptr i32 ptr',
        '%result = call i32 @{target}()\n  %byte = trunc i32 %result to i8\n  ret i8 %byte'),
    'floorResolveEntryPosition': ('void ptr', 'void ptr i32',
        'call void @{target}(ptr %a0)\n  ret void'),
    '_floorInitialize__FUi14FloorEnterMode': ('void ptr i32', 'void ptr i32',
        'call void @{target}(ptr %a0, i32 %a1)\n  ret void'),
    '_floorUpdate__FUi14FloorEnterMode': ('void i32 i32', 'void ptr i32',
        '%guest = ptrtoint ptr %a0 to i32\n  call void @{target}(i32 %guest, i32 %a1)\n  ret void'),
    'sequenceAnimEndCallback': ('void i32 i32', 'void ptr ptr',
        '%guest_model = ptrtoint ptr %a0 to i32\n  %guest_argument = ptrtoint ptr %a1 to i32\n'
        '  call void @{target}(i32 %guest_model, i32 %guest_argument)\n  ret void'),
}
CONSUMERS = {
    'game_evolution_exact_802600E4': {'evolutionWazaLearn': 'signext-i8 ptr i32 i32'},
    'game_gs_light_exact_800DC560': {'GSgfxBackFBDoFrame': 'zeroext-i8 ptr i32 ptr'},
    'game_gs_floor': {
        'floorStartResources': 'void ptr i32',
        'floorInitResources': 'void ptr i32',
    },
    'game_gs_model_anim_suffix_exact_800ED4D4': {'fn_800ED6E4': 'void ptr ptr'},
}
INDIRECT_TYPE = re.compile(r'\((?:ptr|i32)(?:, (?:ptr|i32))*\) (?=%[-\w.]+\()')


def verify_consumer(text, function, expected):
    body = re.search(r'^define [^\n]*@' + function + r'\([^\n]*\n.*?^}', text, re.M | re.S)
    resolved = re.findall(r'^  (%[-\w.]+) = call ptr @colo_fn\(', body[0], re.M) if body else []
    calls = [INDIRECT_TYPE.sub('', line).replace(f'{value}(', '@callback(')
             for value in resolved for line in body[0].splitlines() if f' {value}(' in line]
    if len(calls) != 1 or parse_signature(calls[0])[1] != abi(expected):
        raise ValueError('GC6E01の画面・地点コールバックの間接呼出しが一致しません: ' + function)


def bindings(inputs, registry, addresses):
    definitions = Counter()
    mentions = Counter()
    checked = set()
    ids = re.compile(r'inttoptr \(i32 (' + '|'.join(map(str, SLOTS)) + r') to ptr\)')
    targets = re.compile(r'@(' + '|'.join(map(re.escape, ABI_AND_CALL)) + r')\(')
    aliases = re.compile(r'@(?:' + '|'.join(re.escape(row[1]) for row in SLOTS.values()) + r')\b')
    for unit, text in inputs:
        for function, expected in CONSUMERS.get(unit, {}).items():
            verify_consumer(text, function, expected)
            checked.add(unit)
        for line in text.splitlines():
            if line.startswith('define ') and (match := targets.search(line)):
                name, actual = parse_signature(line)
                if actual != abi(ABI_AND_CALL[name][0]):
                    raise ValueError('GC6E01の画面・地点コールバック元の型が一致しません: ' + name)
                definitions[name] += 1
            if aliases.search(line) and not line.startswith('declare '):
                raise ValueError('GC6E01の画面・地点コールバックに別の参照があります: ' + unit)
            if match := ids.search(line):
                identifier = int(match[1])
                _, _, owner, setter, index, _ = SLOTS[identifier]
                call = re.search(r'\bcall .*?@' + re.escape(setter) + r'\((.*)\) #\d+', line)
                args = split_top(call[1]) if call else ()
                if unit != owner or len(args) <= index or match[0] not in args[index] or len(ids.findall(line)) != 1:
                    raise ValueError('GC6E01の画面・地点コールバックの登録引数が一致しません: ' + unit)
                mentions[identifier] += 1
    if (checked != CONSUMERS.keys() or definitions != Counter({name: 1 for name in ABI_AND_CALL}) or
            mentions != Counter({key: row[5] for key, row in SLOTS.items()})):
        raise ValueError('GC6E01の画面・地点コールバックの呼出しまたは提供元が一致しません')

    ir = []
    for identifier, (address, alias, *_) in SLOTS.items():
        target = alias.rsplit('__c', 1)[0]
        native = 'f_' + hashlib.sha256(alias.encode()).hexdigest()[:24]
        registered = re.findall(r'\{ UINT32_C\((\d+)\), ' + native + r',', registry)
        if (f'{native}(void) __asm__(ORRE_LABEL("{alias}"));' not in registry or
                registered != [str(identifier)] or addresses.get(target) != address):
            raise ValueError('GC6E01の画面・地点コールバックIDまたはDOLアドレスが一致しません: ' + alias)
        source, callback, call = ABI_AND_CALL[target]
        expected = abi(callback)
        params = ', '.join(f'{arg.argument()} %a{i}' for i, arg in enumerate(expected.arguments))
        ir.extend((abi(source).declaration(target), f'define {expected.result.llvm()} @{alias}({params}) {{',
                   'entry:', '  ' + call.format(target=target), '}'))
    return '\n'.join(ir), len(SLOTS)


def build_scene_callbacks(units, registry, addresses, directory, compiler):
    def inputs():
        for unit, (path, expected) in units.items():
            raw = path.read_bytes()
            if hashlib.sha256(raw).hexdigest() != expected:
                raise ValueError('GC6E01の画面・地点コールバック照合対象IRが一致しません: ' + unit)
            yield unit, raw.decode('utf-8')

    ir, count = bindings(inputs(), registry, addresses)
    source = directory / 'scene-callbacks.ll'
    source.write_text(ir, encoding='utf-8')
    obj = source.with_suffix('.o')
    subprocess.run([*compiler, '--no-default-config', '--target=arm64-apple-ios17.4.0',
                    '-Wno-override-module', '-O2', '-c', source, '-o', obj], check=True)
    return obj, count

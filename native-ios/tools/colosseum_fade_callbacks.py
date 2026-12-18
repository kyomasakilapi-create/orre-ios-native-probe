"""Connect the fixed GC6E01 fade callback slots to typed native entry points."""
from collections import Counter
import hashlib
import re
import subprocess

from symbol_bindings import Scalar, Signature, binding_ir, parse_signature


EFFECT = 'game_effect_fade_effect'
DAEMON = 'game_effect_fade'
BYTE = Scalar('i8', 'zeroext')
WORD = Scalar('i32')
PTR = Scalar('ptr')
FLOAT = Scalar('float')
CALLBACK = Signature(BYTE, (BYTE, FLOAT, FLOAT, FLOAT, FLOAT, PTR))
SETTER = Signature(Scalar('void'), (PTR,))
GRID_ARGS = (WORD, PTR, FLOAT, FLOAT, FLOAT, FLOAT)
CARD_FORWARD = 'fn_801C5F6C__c415'

# Fixed DOL addresses and extra-image IDs. The IDs preserve each assignment's
# provenance. Integer callbacks return the low byte used by fadeDaemon.
SLOTS = {
    0x12000028: ('fadeEffectHookFunction_Doku__c243', 0x801C4A44, CALLBACK.arguments),
    0x1200002C: ('fn_801C4CB8__c620', 0x801C4CB8, (WORD, PTR, FLOAT, FLOAT)),
    0x12000030: ('fn_801C54FC__c680', 0x801C54FC, (WORD, FLOAT, FLOAT)),
    0x12000034: ('fn_801C5530__c734', 0x801C5530, GRID_ARGS),
    0x12000038: ('fadeEffectHookFunction_carde__c331', 0x801C4C98, GRID_ARGS),
    0x1200003C: ('fn_801C55D8__c788', 0x801C55D8, GRID_ARGS),
    0x12000040: ('fn_801C5F6C__c969', 0x801C5F6C, GRID_ARGS),
    0x12000044: ('fn_801C5ED0__c886', 0x801C5ED0, GRID_ARGS),
    0x12000048: ('fn_801C5898__c838', 0x801C5898, GRID_ARGS),
    0x1200004C: ('fn_801C5898__c10', 0x801C5898, GRID_ARGS),
    0x12000050: ('fn_801C5F6C__c1001', 0x801C5F6C, GRID_ARGS),
    0x12000054: ('fn_801C5ED0__c931', 0x801C5ED0, GRID_ARGS),
    0x12000058: ('fn_801C5ED0__c141', 0x801C5ED0, GRID_ARGS),
    0x1200005C: ('fn_801C5F6C__c1035', 0x801C5F6C, GRID_ARGS),
}

SET_CALL = re.compile(r'^(  call void @fadeSetFunctionOnly\()i32 noundef '
                      r'ptrtoint \(ptr (inttoptr \(i32 (\d+) to ptr\)) to i32\)(\) #\d+)$', re.M)
SET_DECL = re.compile(r'^declare dso_local void @fadeSetFunctionOnly\(i32 noundef\) #\d+$', re.M)


def wrapper(alias, target, signature):
    if signature == CALLBACK:
        return binding_ir(alias, CALLBACK, target, signature)
    params = ', '.join(f'{arg.argument()} %a{i}' for i, arg in enumerate(CALLBACK.arguments))
    values = {WORD: iter(('%pending',)), PTR: iter(('%a5',)),
              FLOAT: iter(('%a1', '%a2', '%a3', '%a4'))}
    args = ', '.join(f'{arg.argument()} {next(values[arg])}' for arg in signature.arguments)
    return (f'define {BYTE.llvm()} @{alias}({params}) {{\n'
            'entry:\n  %pending = zext i8 %a0 to i32\n'
            f'  %result = call i32 @{target}({args})\n'
            '  %byte = trunc i32 %result to i8\n  ret i8 %byte\n}\n')


def normalize_card_forwarder(effect):
    # The fixed carde body forwards a single call and returns its result. Its
    # legacy float declaration selects an FP return register on ARM64, while
    # the actual callee returns a word and fadeDaemon consumes the low byte.
    name = 'fadeEffectHookFunction_carde'
    body = re.search(r'^define dso_local float @' + name + r'\([^\n]*\n.*?^}', effect, re.M | re.S)
    decl = re.findall(r'^declare [^\n]*@' + CARD_FORWARD + r'\([^\n]*', effect, re.M)
    calls = list(re.finditer(r'^  (%[-\w.]+) = call float @' + CARD_FORWARD + r'\([^\n]*',
                             body[0], re.M)) if body else []
    legacy = Signature(FLOAT, GRID_ARGS)
    if (not body or len(decl) != 1 or effect.count('@' + CARD_FORWARD + '(') != 2 or
            effect.count('@' + name + '(') != 1 or len(calls) != 1 or
            parse_signature(body[0])[1] != legacy or parse_signature(decl[0])[1] != legacy or
            parse_signature(calls[0][0])[1] != legacy or
            re.findall(r'^  ret [^\n]+', body[0], re.M) != ['  ret float ' + calls[0][1]]):
        raise ValueError('GC6E01のcardeからの戻り値の受け渡しが一致しません')
    forwarded = body[0].replace('define dso_local float @', 'define dso_local i32 @', 1)
    forwarded = forwarded.replace('call float @' + CARD_FORWARD, 'call i32 @fn_801C5F6C', 1)
    forwarded = forwarded.replace('ret float ' + calls[0][1], 'ret i32 ' + calls[0][1], 1)
    return effect.replace(body[0], forwarded, 1).replace(decl[0] + '\n', '', 1)


def plan(inputs, registry, addresses):
    effect, daemon = inputs[EFFECT], inputs[DAEMON]
    allowed = set(SLOTS)
    uses = list(SET_CALL.finditer(effect))
    if Counter(int(use[3]) for use in uses) != Counter(allowed) or len(SET_DECL.findall(effect)) != 1:
        raise ValueError('GC6E01のフェード登録引数が変わりました')
    if len(re.findall(r'@fadeSetFunctionOnly\b', effect)) != len(uses) + 1:
        raise ValueError('GC6E01のフェード登録に未確認の参照があります')
    setter = re.findall(r'^define [^\n]*@fadeSetFunctionOnly\([^\n]*', daemon, re.M)
    if len(setter) != 1 or parse_signature(setter[0])[1] != SETTER:
        raise ValueError('GC6E01のフェード登録の型が一致しません')
    body = re.search(r'^define [^\n]*@fadeDaemon\(\).*?^}', daemon, re.M | re.S)
    resolved = re.findall(r'^  (%[-\w.]+) = call ptr @colo_fn\(', body[0], re.M) if body else []
    calls = [line.replace(f'{value}(', '@callback(') for value in resolved
             for line in body[0].splitlines() if f' {value}(' in line]
    if sum(parse_signature(line)[1] == CALLBACK for line in calls) != 1:
        raise ValueError('GC6E01のfadeDaemonの間接呼出しの型が一致しません')

    id_pattern = re.compile(r'\b(?:' + '|'.join(map(str, sorted(allowed))) + r')\b')
    names = {alias for alias, _, _ in SLOTS.values()}
    symbols = re.compile(r'@(?:' + '|'.join(map(re.escape, sorted(names))) + r')\b')
    for unit, text in inputs.items():
        if unit != EFFECT and (id_pattern.search(text) or symbols.search(text) or
                               '@fadeEffectHookFunction_carde(' in text or '@' + CARD_FORWARD in text):
            raise ValueError('GC6E01のフェードの追加IDに別の参照があります: ' + unit)
        if unit not in (EFFECT, DAEMON) and '@fadeSetFunctionOnly(' in text:
            raise ValueError('GC6E01のフェード登録に別の呼出しがあります: ' + unit)
    if len(id_pattern.findall(effect)) != len(uses) or any(
            symbols.search(line) and not line.startswith('declare ') for line in effect.splitlines()):
        raise ValueError('GC6E01のフェードの追加IDに別の参照があります')

    effect = normalize_card_forwarder(effect)
    imports, wrappers = {}, []
    for extra_id, (alias, address, args) in SLOTS.items():
        target = alias.rsplit('__c', 1)[0]
        native = 'f_' + hashlib.sha256(alias.encode()).hexdigest()[:24]
        registration = re.findall(r'\{ UINT32_C\((\d+)\), ' + native + r', (?:NULL|"v") \}', registry)
        if (f'{native}(void) __asm__(ORRE_LABEL("{alias}"));' not in registry or
                registration != [str(extra_id)] or addresses.get(target) != address):
            raise ValueError('GC6E01のフェード追加IDまたはDOLアドレスが一致しません: ' + alias)
        definitions = re.findall(r'^define [^\n]*@' + target + r'\([^\n]*', effect, re.M)
        signature = Signature(BYTE if args == CALLBACK.arguments else WORD, args)
        if len(definitions) != 1 or parse_signature(definitions[0])[1] != signature:
            raise ValueError('GC6E01のフェード提供元の型が一致しません: ' + target)
        imports[target] = signature.declaration(target)
        wrappers.append(wrapper(alias, target, signature))

    # The numeric value remains a logical guest function address until colo_fn
    # resolves it. No host function pointer is truncated into the guest field.
    effect = SET_CALL.sub(r'\1ptr noundef \2\4', effect)
    effect = SET_DECL.sub(SETTER.declaration('fadeSetFunctionOnly'), effect)
    return effect, '\n'.join([*imports.values(), *wrappers])


def build_fade_callbacks(units, registry, addresses, directory, compiler):
    inputs = {}
    for unit, (path, expected) in units.items():
        raw = path.read_bytes()
        if hashlib.sha256(raw).hexdigest() != expected:
            raise ValueError('GC6E01のフェード照合対象IRが一致しません: ' + unit)
        inputs[unit] = raw.decode('utf-8')
    effect, wrappers = plan(inputs, registry, addresses)
    output = directory / 'fade-callbacks'
    output.mkdir(exist_ok=True)
    objects = []
    for unit, ir in ((EFFECT, effect), ('bindings', wrappers)):
        source = output / (unit + '.ll')
        source.write_text(ir, encoding='utf-8')
        obj = source.with_suffix('.o')
        subprocess.run([*compiler, '--no-default-config', '--target=arm64-apple-ios17.4.0',
                        '-O2', '-ffp-contract=off', '-fno-stack-protector', '-Wno-override-module',
                        '-c', source, '-o', obj], check=True)
        objects.append(obj)
    return {EFFECT: objects[0]}, objects[1], len(SLOTS)

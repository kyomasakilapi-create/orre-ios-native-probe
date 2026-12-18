"""Bind callbacks used by the fixed GC6E01 Pokémon iterator and damage preview."""
from collections import Counter
import hashlib
import re
import subprocess

from colosseum_g1_aliases import abi
from extra_data import split_top
from symbol_bindings import parse_signature


ITERATOR = 'fightFloorLoopValidFightOutPokemon'
CONSUMER = 'game_fight_floor_candidate_801F37B0'
CALLBACK = abi('zeroext-i8 ptr zeroext-i16 ptr')
DAMAGE = 'fightSeqGetNromalWazaDamage'
DAMAGE_CONSUMER = 'game_fight_seq_candidate_80211170'
DAMAGE_CALLBACK = abi('void i32 i32 i32 i32')
SETTER_CALL = re.compile(r'\bcall .*?@(' + ITERATOR + '|' + DAMAGE + r')(?:__c\d+)?\((.*)\) #\d+')
# Slot, fixed DOL address, registration unit suffix, occurrences, legacy name,
# and the ABI of its actual provider. The iterator passes (record, slot, work).
ROWS = """
12000064 801f1c98 fight_floor_candidate_801F1B14 1 _fightFloorGetFightTrainerFightOutPokemonPtrArySub__FPvUsPv__c624 i32 i32 zeroext-i16 ptr
1200006c 801f34ec fight_floor_exact_801F33E8 1 _fightFloorGetFightOutPokemonPtrAryPokemonTokuseiDataIdFirstSub__FPvUsPv__c1869 i32 ptr i32 ptr
12000070 801f3678 fight_floor_exact_801F33E8 1 _fightFloorCheckFightOutPokemonPtrAryPokemonTokuseiDataIdSub__FPvUsPv__c1890 i32 ptr i32 ptr
12000074 801f3678 fight_floor_exact_801F4460 2 _fightFloorCheckFightOutPokemonPtrAryPokemonTokuseiDataIdSub__FPvUsPv__c1941 i32 ptr i32 ptr
12000078 801f3678 fight_floor_exact_801F4460 2 _fightFloorCheckFightOutPokemonPtrAryPokemonTokuseiDataIdSub__FPvUsPv__c2084 i32 ptr i32 ptr
1200007c 802181d8 fight_range_exact_80217E20 1 _fightSeqWsHorobinoutaSub__FPvUsPv__c501 i32 ptr zeroext-i16 ptr
12000080 8021c638 fight_range_exact_8021C0F4 1 fn_8021C638__c805 i32 i32 i32 i32
12000084 8021df3c fight_range_exact_8021D9C0 1 fn_8021DF3C__c261 i32 ptr
12000088 80222ef0 fight_range_exact_80222C44 1 _fightCheckFaintedFightOutPokemonSub__c262 i32 i32
1200008c 8022eb9c fight_range_exact_8022DCB8 1 _fightCheckForecastSub__c1142 i32 i32 i32 ptr
12000090 8023011c fight_range_exact_8022FE20 1 _fightDoKizetuScriptSub__c640 zeroext-i8 ptr
12000094 8022e34c fight_range_exact_8022FE20 1 _fightDoIkakuSub__c264 i32 i32 i32 ptr
12000098 8022e1f8 fight_range_exact_8022FE20 1 _fightDoTraceSub__c164 i32 i32
1200009c 80230088 fight_range_exact_8022FE20 1 fn_80230088__c507 i32 i32
120000a0 8022e34c fight_range_exact_8022FE20 1 _fightDoIkakuSub__c434 i32 i32 i32 ptr
120000a4 8022e1f8 fight_range_exact_8022FE20 1 _fightDoTraceSub__c353 i32 i32
120000a8 80230088 fight_range_exact_8022FE20 1 fn_80230088__c572 i32 i32
120000ac 80236268 fight_range_8023565C_exact 2 fn_80236268__c747 i32 i32 i32 ptr
120000b0 80236268 fight_range_8023565C_exact 3 fn_80236268__c694 i32 i32 i32 ptr
120000b4 80250bbc fight_trainer_ai_waza_damage 1 _fightTrainerAiWazaDamage203SubPre__FP13FIGHT_TRAINERUsP15FightOutPokemonP15FightOutPokemon__c170 i32 ptr i32 i32
120000b8 80252078 fight_trainer_ai_waza_damage 1 _fightTrainerAiWazaDamage126SubPre__FP13FIGHT_TRAINERUsP15FightOutPokemonP15FightOutPokemon__c756 i32 ptr i32 i32
120000bc 80252248 fight_trainer_ai_waza_damage 1 _fightTrainerAiWazaDamage122SubPre__FP13FIGHT_TRAINERUsP15FightOutPokemonP15FightOutPokemon__c907 i32 ptr i32 i32
120000c0 80252678 fight_trainer_ai_waza_damage 1 _fightTrainerAiWazaDamage104SubPre1__FP13FIGHT_TRAINERUsP15FightOutPokemonP15FightOutPokemon__c1143 i32 ptr i32 i32
120000c4 80252634 fight_trainer_ai_waza_damage 1 _fightTrainerAiWazaDamage104SubPre2__FP13FIGHT_TRAINERUsP15FightOutPokemonP15FightOutPokemon__c1112 i32 ptr i32 i32
120000c8 802525f0 fight_trainer_ai_waza_damage 1 _fightTrainerAiWazaDamage104SubPre3__FP13FIGHT_TRAINERUsP15FightOutPokemonP15FightOutPokemon__c1081 i32 ptr i32 i32
120000cc 80261ef8 fight_menu 1 _fightMenuAllFightOutPokemonCloseStatusMenuSubCloseCheck__FPvUsPv__c935 i32 ptr i32
120000d0 80261ef8 fight_menu_candidate_80263BC8 1 _fightMenuAllFightOutPokemonCloseStatusMenuSubCloseCheck__FPvUsPv__c891 i32 ptr i32
"""


def bindings(inputs, registry, addresses):
    rows = {}
    targets = {}
    for line in ROWS.splitlines():
        if not line:
            continue
        identifier, address, unit, count, alias, types = line.split(maxsplit=5)
        target = alias.rsplit('__c', 1)[0]
        expected = abi(types)
        targets[target] = expected
        rows[str(int(identifier, 16))] = (address, 'game_' + unit, int(count), alias, target)

    definitions = Counter()
    mentions = Counter()
    decimals = re.compile(r'\b(?:' + '|'.join(rows) + r')\b')
    providers = re.compile(r'@(' + '|'.join(map(re.escape, targets)) + r')\(')
    aliases = re.compile(r'@(?:' + '|'.join(re.escape(row[3]) for row in rows.values()) + r')\b')
    for unit, text in inputs:
        for line in text.splitlines():
            if line.startswith('define ') and (match := providers.search(line)):
                name, actual = parse_signature(line)
                if actual != targets[name]:
                    raise ValueError('GC6E01の戦闘コールバック元のABIが一致しません: ' + name)
                definitions[name] += 1
            if aliases.search(line) and not line.startswith('declare '):
                raise ValueError('GC6E01の戦闘コールバックに直接参照があります: ' + unit)
            if match := decimals.search(line):
                identifier = match[0]
                assignment = SETTER_CALL.search(line)
                preview = unit == 'game_fight_trainer_ai_waza_damage'
                callee = DAMAGE if preview else ITERATOR
                args = split_top(assignment[2]) if assignment and assignment[1] == callee else ()
                if (unit != rows[identifier][1] or len(args) != (8 if preview else 4) or
                        len(decimals.findall(line)) != 1 or
                        f'inttoptr (i32 {identifier} to ptr)' not in args[6 if preview else 1]):
                    raise ValueError('GC6E01の戦闘コールバックの登録引数が一致しません: ' + unit)
                mentions[identifier] += 1
        if unit in (CONSUMER, DAMAGE_CONSUMER):
            callee, expected = (ITERATOR, CALLBACK) if unit == CONSUMER else (DAMAGE, DAMAGE_CALLBACK)
            body = re.search(r'^define [^\n]*@' + callee + r'\([^\n]*\n.*?^}', text, re.M | re.S)
            resolved = re.findall(r'^  (%[-\w.]+) = call ptr @colo_fn\(', body[0], re.M) if body else []
            calls = [line.replace('(i32, i32, i32, i32) ', '').replace(f'{value}(', '@callback(') for value in resolved
                     for line in body[0].splitlines() if f' {value}(' in line]
            if len(calls) != 2 or any(parse_signature(line)[1] != expected for line in calls):
                raise ValueError('GC6E01の戦闘コールバックの間接呼出しが一致しません')
    if definitions != Counter({name: 1 for name in targets}) or mentions != Counter(
            {identifier: row[2] for identifier, row in rows.items()}):
        raise ValueError('GC6E01の戦闘コールバックの提供元または参照数が一致しません')

    wrappers = []
    for identifier, (address, unit, _, alias, target) in rows.items():
        native = 'f_' + hashlib.sha256(alias.encode()).hexdigest()[:24]
        registered = re.findall(r'\{ UINT32_C\((\d+)\), ' + native + r',', registry)
        if (f'{native}(void) __asm__(ORRE_LABEL("{alias}"));' not in registry or
                registered != [identifier] or addresses.get(target) != int(address, 16)):
            raise ValueError('GC6E01の戦闘コールバックIDまたはDOLアドレスが一致しません: ' + alias)
        source = targets[target]
        if unit == 'game_fight_trainer_ai_waza_damage':
            wrappers.append(f'define void @{alias}(i32 %trainer, i32 %slot, i32 %attacker, i32 %defender) {{\n'
                            'entry:\n  %logical = inttoptr i32 %trainer to ptr\n'
                            f'  call i32 @{target}(ptr %logical, i32 %slot, i32 %attacker)\n  ret void\n}}')
            continue
        substitutions = (
            {'ptr': '%record', 'i32': '%guest_record'},
            {'i16': '%slot', 'i32': '%unsigned_slot'},
            {'ptr': '%work', 'i32': '%guest_work'},
        )
        args = ', '.join(f'{arg.argument()} {choices[arg.kind]}'
                         for arg, choices in zip(source.arguments, substitutions))
        lines = [f'define zeroext i8 @{alias}(ptr %record, i16 zeroext %slot, ptr %work) {{',
                 'entry:', '  %guest_record = ptrtoint ptr %record to i32',
                 '  %unsigned_slot = zext i16 %slot to i32',
                 '  %guest_work = ptrtoint ptr %work to i32',
                 f'  %result = call {source.result.llvm()} @{target}({args})']
        if source.result.kind == 'i32':
            lines.extend(('  %byte = trunc i32 %result to i8', '  ret i8 %byte'))
        else:
            lines.append('  ret i8 %result')
        wrappers.append('\n'.join([*lines, '}']))
    return '\n'.join([*(sig.declaration(name) for name, sig in targets.items()), *wrappers]), len(wrappers)


def build_fight_callbacks(units, registry, addresses, directory, compiler):
    def inputs():
        for unit, (path, expected) in units.items():
            raw = path.read_bytes()
            if hashlib.sha256(raw).hexdigest() != expected:
                raise ValueError('GC6E01の戦闘コールバック照合対象IRが一致しません: ' + unit)
            yield unit, raw.decode('utf-8')

    ir, count = bindings(inputs(), registry, addresses)
    source = directory / 'fight-callbacks.ll'
    source.write_text(ir, encoding='utf-8')
    obj = source.with_suffix('.o')
    subprocess.run([*compiler, '--no-default-config', '--target=arm64-apple-ios17.4.0',
                    '-Wno-override-module', '-O2', '-c', source, '-o', obj], check=True)
    return obj, count

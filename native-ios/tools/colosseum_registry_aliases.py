"""Normalize legacy declarations after checking every call and the fixed provider."""
from collections import defaultdict
import hashlib
import re
import subprocess

from colosseum_g1_aliases import specs
from symbol_bindings import Scalar, binding_ir, parse_signature


ALIAS = re.compile(r'@("?)([A-Za-z_][\w.$]*__c\d+)\1(?![-\w.$])')
DEFINITION = re.compile(r'^define (?!(?:[^@]*\b(?:internal|private|available_externally)\b))[^@]*@([^ (]+)\(')
CALL_TYPE = re.compile(r'\((?:(?:ptr|i\d+|float|double|\.\.\.)(?:, )?)*\) (?=@[\w.$]+\()')
DIRECT_CALL = re.compile(r'^\s*(?:%[-\w.$]+ = )?(?:(?:tail|notail) )?call ')


def signature(line, name):
    try:
        found, abi = parse_signature(line)
    except ValueError:
        return None
    return abi if found == name else None


WORD = Scalar('i32')
VOID = Scalar('void')
PROMOTED = frozenset(Scalar(kind, extension) for kind in ('i8', 'i16')
                     for extension in ('signext', 'zeroext'))


def compatible_abi(caller, provider):
    # Legacy C declarations promote byte and halfword arguments to integer words.
    # Keep the conversion limited to those types and use the declared extension
    # when widening. A void call can discard the provider's result.
    if caller.result not in (provider.result, VOID) and not (caller.result == WORD and provider.result in PROMOTED):
        return False
    if len(caller.arguments) != len(provider.arguments):
        return False
    return all(old == new or (old == WORD and new in PROMOTED) or (new == WORD and old in PROMOTED)
               for old, new in zip(caller.arguments, provider.arguments, strict=True))


def plan(inputs):
    provided = defaultdict(list)
    declarations = defaultdict(dict)
    calls = defaultdict(list)
    excluded = {alias for alias, *_ in specs()}
    for unit, text in inputs:
        for row, line in enumerate(text.splitlines()):
            if match := DEFINITION.match(line):
                provided[match[1].strip('"')].append(line)
            hits = ALIAS.findall(line)
            if not hits:
                continue
            if len(hits) != 1:
                excluded.update(name for _, name in hits)
                continue
            quoted, alias = hits[0]
            if quoted:
                excluded.add(alias)
            if alias in excluded:
                continue
            if line.startswith('declare '):
                variadic = bool(re.search(r'\.\.\.\)', line))
                declared = None if variadic else signature(line, alias)
                if unit in declarations[alias] or (not variadic and not declared):
                    excluded.add(alias)
                declarations[alias][unit] = row, declared
            elif DIRECT_CALL.match(line):
                fixed, n = CALL_TYPE.subn('', line, count=1)
                abi = signature(fixed, alias)
                if abi:
                    calls[alias].append((unit, row, fixed, abi, n))
                else:
                    excluded.add(alias)
            else:
                excluded.add(alias)

    rewrites = defaultdict(dict)
    imports = {}
    wrappers = []
    for alias in sorted(calls.keys() - excluded):
        target = alias.rsplit('__c', 1)[0]
        uses = calls[alias]
        defined = provided[target]
        declared = declarations[alias]
        if len(defined) != 1 or alias in provided or declared.keys() != {use[0] for use in uses}:
            continue
        provider = signature(defined[0], target)
        caller = uses[0][3]
        if not provider or any(use[3] != caller for use in uses) or not compatible_abi(caller, provider):
            continue
        variadic = {unit for unit, (_, abi) in declared.items() if abi is None}
        if any(abi != caller for unit, (_, abi) in declared.items() if unit not in variadic):
            continue
        if variadic:
            if variadic != declared.keys() or any(not use[4] for use in uses):
                continue
        elif caller == provider:
            # The original exact-ABI alias pass already supplies this symbol.
            continue
        imports[target] = provider.declaration(target)
        wrappers.append(binding_ir(alias, caller, target, provider, integer_adaptation=True,
                                   discard_result=caller.result == VOID))
        if variadic:
            for unit, (row, _) in declared.items():
                rewrites[unit][row] = caller.declaration(alias)
            for unit, row, fixed, _, _ in uses:
                rewrites[unit][row] = fixed
    return rewrites, '\n'.join([*imports.values(), *wrappers]), len(wrappers)


def build_registry_aliases(units, directory, compiler):
    def read(unit):
        path, digest = units[unit]
        contents = path.read_bytes()
        if hashlib.sha256(contents).hexdigest() != digest:
            raise ValueError('GC6E01の関数表用の別名照合対象IRが一致しません: ' + unit)
        return contents.decode('utf-8')

    rewrites, wrappers, count = plan((unit, read(unit)) for unit in units)
    if not count:
        return {}, None, 0
    output = directory / 'registry-aliases'
    output.mkdir(exist_ok=True)

    def compile_ir(name, text):
        ir = output / (name + '.ll')
        ir.write_text(text, encoding='utf-8')
        obj = ir.with_suffix('.o')
        subprocess.run([*compiler, '--no-default-config', '--target=arm64-apple-ios17.4.0',
                        '-Wno-override-module', '-O2', '-c', ir, '-o', obj], check=True)
        return obj

    changed = {}
    for unit, replacement in rewrites.items():
        lines = read(unit).splitlines()
        for row, fixed in replacement.items():
            lines[row] = fixed
        changed[unit] = compile_ir(unit, '\n'.join(lines) + '\n')
    return changed, compile_ir('bindings', wrappers), count

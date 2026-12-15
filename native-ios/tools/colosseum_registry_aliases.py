"""Normalize variadic legacy declarations only when every call matches the fixed provider."""
from collections import defaultdict
import hashlib
import re
import subprocess

from colosseum_g1_aliases import specs
from symbol_bindings import binding_ir, parse_signature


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
            if line.startswith('declare ') and re.search(r'\.\.\.\)', line):
                if unit in declarations[alias]:
                    excluded.add(alias)
                declarations[alias][unit] = row
            elif DIRECT_CALL.match(line):
                fixed, n = CALL_TYPE.subn('', line, count=1)
                abi = signature(fixed, alias)
                if abi and n == 1:
                    calls[alias].append((unit, row, fixed, abi))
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
        if len(defined) != 1 or alias in provided or declarations[alias].keys() != {use[0] for use in uses}:
            continue
        abi = signature(defined[0], target)
        if not abi or any(use[3] != abi for use in uses):
            continue
        imports[target] = abi.declaration(target)
        wrappers.append(binding_ir(alias, abi, target, abi))
        for unit, row in declarations[alias].items():
            rewrites[unit][row] = abi.declaration(alias)
        for unit, row, fixed, _ in uses:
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

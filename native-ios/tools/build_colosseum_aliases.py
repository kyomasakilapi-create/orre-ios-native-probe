"""GC6E01の関数別名を、同じABIの静的関数へ接続する。"""
import argparse
from collections import Counter, defaultdict
import hashlib
import json
from pathlib import Path
import re
import subprocess

from audit_colosseum_link import prepared_objects
from static_source_plan import source_plan
from symbol_bindings import Scalar, Signature, binding_ir, parse_signature
from xd_static_tools import compiler


BLOCK_ALIAS = re.compile(r'([A-Za-z_][\w.$]*)__c\d+$')
REFERENCE = re.compile(r'@("[-\w.$]+"|[-\w.$]+)')
INTERNAL = re.compile(r'\b(?:internal|private|available_externally)\b')
CALL = re.compile(r'\bcall\b')
TOOL_ALLOC_ALIAS = '_Z15_toolentryAllocm'
TOOL_ALLOC_PROVIDER = '_toolentryAlloc__FUl'
TOOL_ALLOC_ABI = Signature(Scalar('i16', 'zeroext'), (Scalar('i32'),))


def signature(line, name):
    try:
        matched, result = parse_signature(line)
        return result if matched == name else None
    except ValueError:
        return None


def bindings(aliases, texts):
    providers, declarations, calls = defaultdict(list), defaultdict(set), defaultdict(set)
    tool_alloc_calls = 0
    bases = set(aliases.values())
    for text in texts:
        for line in text.splitlines():
            if line.startswith(('define ', 'declare ')):
                match = REFERENCE.search(line)
                if not match:
                    continue
                name = match[1].strip('"')
                if name in bases and line.startswith('define ') and not INTERNAL.search(line[:match.start()]):
                    providers[name].append(signature(line, name))
                if name in aliases and line.startswith('declare '):
                    declarations[name].add(signature(line, name))
            elif '__c' in line or TOOL_ALLOC_ALIAS in line:
                for match in REFERENCE.finditer(line):
                    name = match[1].strip('"')
                    if name in aliases:
                        direct = CALL.search(line[:match.start()]) and line[match.end():].startswith('(')
                        calls[name].add(signature(line, name) if direct else None)
                        if name == TOOL_ALLOC_ALIAS and direct:
                            tool_alloc_calls += 1

    selected, pending = {}, {}
    for alias, base in sorted(aliases.items()):
        candidates, declared = providers[base], declarations[alias]
        if len(candidates) != 1:
            pending[alias] = 'missing_provider' if not candidates else 'ambiguous_provider'
        elif len(declared) != 1 or None in declared or not candidates[0]:
            pending[alias] = 'unsupported_or_mixed_abi'
        elif candidates[0] not in declared:
            pending[alias] = 'unequal_abi'
        elif not calls[alias] <= declared:
            pending[alias] = 'unsupported_reference'
        elif alias == TOOL_ALLOC_ALIAS and (candidates[0] != TOOL_ALLOC_ABI or tool_alloc_calls != 2):
            pending[alias] = 'unexpected_tool_alloc_abi_or_call_count'
        else:
            selected[alias] = (base, candidates[0])
    return selected, pending


def build(root, clang=None):
    root = root.resolve()
    directory = root / 'build'
    report = json.loads((root / 'reports/colosseum-static-link.json').read_text(encoding='utf-8'))
    if not report['verified_duplicate_providers'] or report['disc_id'] != 'GC6E01':
        raise ValueError('提供元を固定したGC6E01のリンク診断が必要です')
    aliases = {}
    for symbol in report['all_objects']['undefined_symbols']:
        name = symbol.removeprefix('_')
        if name == TOOL_ALLOC_ALIAS:
            aliases[name] = TOOL_ALLOC_PROVIDER
            continue
        matched = BLOCK_ALIAS.fullmatch(name)
        if matched:
            aliases[name] = matched[1]

    units = [row['unit'] for row in source_plan(directory / 'native-port-colosseum-pin/build')]
    objects = prepared_objects(root, units)
    manifest_path = directory / 'native-ios-colosseum-link-prepared/manifest.json'
    prepared = manifest_path.read_bytes()
    prepared_hash = hashlib.sha256(prepared).hexdigest()
    if prepared_hash != report['prepared_manifest_sha256']:
        raise ValueError('リンク診断後に、準備済みGC6E01オブジェクトが変わりました')
    provenance = {row['単位']: row['生成IRのSHA256'] for row in json.loads(prepared)['単位別']}

    def inputs():
        for unit, path in zip(units, objects, strict=True):
            text = path.with_suffix('.ll').read_bytes()
            if hashlib.sha256(text).hexdigest() != provenance[unit]:
                raise ValueError('リンク対象IRのハッシュが一致しません: ' + unit)
            yield text.decode('utf-8')

    selected, pending = bindings(aliases, inputs())
    if not selected:
        raise ValueError('固定版の同一ABIの別名を確認できません')
    declarations, wrappers = {}, []
    for alias, (base, abi) in selected.items():
        declarations[base] = abi.declaration(base)
        wrappers.append(binding_ir(alias, abi, base, abi))
    output = directory / 'native-ios-colosseum-bindings'
    output.mkdir(exist_ok=True)
    source, obj = output / 'bindings.ll', output / 'bindings.o'
    source.write_text('\n'.join(declarations.values()) + '\n\n' + '\n'.join(wrappers), encoding='utf-8')
    subprocess.run([*compiler(root, clang), '--no-default-config', '--target=arm64-apple-ios17.4.0',
                    '-Wno-override-module', '-O2', '-c', str(source), '-o', str(obj)], check=True)
    report = {'disc_id': 'GC6E01', 'prepared_manifest_sha256': prepared_hash,
              'bindings_sha256': hashlib.sha256(obj.read_bytes()).hexdigest(), 'linked_aliases': len(selected),
              'bindings': {name: pair[0] for name, pair in selected.items()},
              'remaining_by_reason': dict(Counter(pending.values())), 'remaining_aliases': pending}
    (output / 'manifest.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
    print(f'GC6E01: 同一ABIの別名接続 {len(selected)}、未接続 {len(pending)}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', required=True, type=Path)
    parser.add_argument('--clang', help='Clangのコマンド。例: zig clang')
    args = parser.parse_args()
    build(args.root, args.clang)

"""Compile the fixed port's existing THP decoder for the GC6E01 boot path."""
import hashlib
import re
import subprocess

from colosseum_renderer_ir import compile_abi_sources
from colosseum_gx_archive import check_provider_signatures
from symbol_bindings import Scalar, Signature, parse_signature
from xd_battle_rules import check_selected_rules, select_rules
from xd_static_tools import compiler_include


PTR = Scalar('ptr')
WORD = Scalar('i32')
ABI = {'THPInit': Signature(WORD, ()),
       'THPVideoDecode': Signature(WORD, (PTR,) * 5),
       'THPAudioDecode': Signature(WORD, (PTR, PTR, WORD))}
CALLERS = {'dolphin_thp_THPPlayer': 'THPInit',
           'dolphin_thp_THPVideoDecode': 'THPVideoDecode',
           'dolphin_thp_THPAudioDecode': 'THPAudioDecode'}
DECODERS = {'THPDec': {'THPInit', 'THPVideoDecode'}, 'THPAudio': {'THPAudioDecode'}}
IMPORTS = {'DCFlushRange', 'orre_rules_thp_zero', 'lrintf', 'memcpy', 'memset', '__memcpy_chk', '__memset_chk'}


def verify_calls(units):
    checked = {}
    names = re.compile(r'@(' + '|'.join(ABI) + r')\b')
    for unit, (path, digest) in units.items():
        if unit not in CALLERS:
            continue
        data = path.read_bytes()
        if hashlib.sha256(data).hexdigest() != digest:
            raise ValueError(f'{unit}: THP呼出元のIRが一致しません')
        references = []
        for line in data.decode('utf-8').splitlines():
            if not (match := names.search(line)):
                continue
            symbol = CALLERS[unit]
            if (match[1] != symbol or not (line.startswith('declare ') or
                    re.search(r'\bcall\b', line[:match.start()])) or
                    parse_signature(line) != (symbol, ABI[symbol])):
                raise ValueError(f'{unit}: THPデコーダーの呼出ABIが一致しません')
            references.append(line.startswith('declare '))
        if references.count(True) != 1 or references.count(False) != 1:
            raise ValueError(f'{unit}: THPデコーダーの呼出数が一致しません')
        checked[unit] = CALLERS[unit]
    if checked.keys() != CALLERS.keys():
        raise ValueError('THPデコーダーの呼出元が不足しています')
    return checked


def build_thp_providers(units, native, port, output, clang, headers, cxx_headers):
    checked = verify_calls(units)
    work = output / 'thp-providers'
    work.mkdir(exist_ok=True)
    sdk = port / 'ext'
    # The independent GC6E01 link compiles the fixed decoder from the
    # same pinned port used by the XD renderer build.
    subprocess.run(['git', '-C', port, 'diff', '--quiet', 'HEAD', '--', 'ext/sms_thp'], check=True)
    (_, bridge), = compile_abi_sources(native, port, work, clang, headers, cxx_headers, (native / 'core/xd_thp.c',))
    check_provider_signatures(bridge.read_text(encoding='utf-8'), ABI)
    compiler = [*clang, '--no-default-config', '--target=arm64-apple-ios17.4.0', '-O2',
                '-ffp-contract=off', '-fno-stack-protector']
    sources = [bridge]
    for name, symbols in DECODERS.items():
        renames = {symbol: 'orre_rules_' + symbol for symbol in symbols}
        output_ir = work / (name + '.ll')
        source = sdk / 'sms_thp' / (name + '.c')
        subprocess.run([*compiler, '-ffreestanding', '-nostdinc', '-std=gnu99',
                        '-fno-strict-aliasing', '-fwrapv', '-DTARGET_PC=1', '-DGEKKO', '-DNDEBUG=1',
                        '-DVERSION_GMSE01', '-DDCZeroRange=orre_rules_thp_zero',
                        *('-D' + symbol + '=' + alias for symbol, alias in sorted(renames.items())),
                        '-include', str(sdk / 'port_headers/port_compat.h'),
                        *('-I' + str(sdk / path) for path in ('port_headers/port_include', 'dolphin_sdk/include',
                                                              'sms_gx/include', 'port_headers')),
                        '-isystem', str(compiler_include(clang)), '-isystem', str(headers),
                        '-S', '-emit-llvm', source, '-o', output_ir], check=True)
        text = select_rules(output_ir.read_text(encoding='utf-8'), set(renames.values()))
        check_selected_rules(text, set(renames.values()), IMPORTS)
        check_provider_signatures(text, {renames[symbol]: ABI[symbol] for symbol in symbols})
        output_ir.write_text(text, encoding='utf-8')
        sources.append(output_ir)
    objects = [path.with_suffix('.o') for path in sources]
    for source, obj in zip(sources, objects, strict=True):
        subprocess.run([*compiler, '-c', source, '-o', obj], check=True)
    return objects, checked

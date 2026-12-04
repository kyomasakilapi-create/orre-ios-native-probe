"""固定版の共有設定からGC6E01の音量関数だけを取り出す。"""
import hashlib
import re
import subprocess

from symbol_bindings import Scalar, Signature, parse_signature
from xd_battle_rules import check_selected_rules, select_rules


SETTINGS_SHA256 = '273a20171cb4b7c0f67ec482c5d673d30bd22e44c4388da690417bbee513cc50'
VOLUME_ABI = {
    'colo_volume_master': Signature(Scalar('i32'), ()),
    'colo_volume_group': Signature(Scalar('i32'), (Scalar('i32'),)),
}
VOLUME_IMPORTS = {'getenv', 'atoi', 'strtol', 'colo_log'}
PRIVATE_GLOBAL = re.compile(r'^@(?:"[^"\n]+"|[-\w.$]+) = (?:internal|private)\b')
VOLUME_REFERENCE = re.compile(r'@(colo_volume_(?:master|group))\b(?![-\w.$])')


def check_volume_provider(text):
    check_selected_rules(text, set(VOLUME_ABI), VOLUME_IMPORTS)
    signatures = {}
    for line in text.splitlines():
        if line.startswith('@') and not PRIVATE_GLOBAL.match(line):
            raise ValueError('音量の共有実装に追加の公開データがあります')
        if line.startswith('define ') and VOLUME_REFERENCE.search(line):
            name, signature = parse_signature(line)
            signatures[name] = signature
    if signatures != VOLUME_ABI:
        raise ValueError('固定版の音量関数のABIが一致しません')


def check_volume_calls(text, expected):
    counts = {name: 0 for name in expected}
    for line in text.splitlines():
        match = VOLUME_REFERENCE.search(line)
        if not match:
            continue
        name = match[1]
        if name not in expected or not (line.startswith('declare ') or re.search(r'\bcall\b', line[:match.start()])):
            raise ValueError('固定版の音量関数の参照形式が一致しません: ' + name)
        if parse_signature(line) != (name, VOLUME_ABI[name]):
            raise ValueError('固定版の音量関数の呼出しABIが一致しません: ' + name)
        if not line.startswith('declare '):
            counts[name] += 1
    if counts != expected:
        raise ValueError(f'固定版の音量関数の呼出し数が一致しません: {counts}')


def build_volume_ir(port, output, compiler, flags):
    source = port / 'host/settings.c'
    if hashlib.sha256(source.read_bytes()).hexdigest() != SETTINGS_SHA256:
        raise ValueError('固定版の音量設定ソースが一致しません')
    llvm = subprocess.check_output([*compiler, *flags, '-std=gnu11', '-DCOLO_XD=0',
                                    '-I' + str(port / 'ext/port_headers'), '-I' + str(port / 'host'),
                                    '-S', '-emit-llvm', source, '-o', '-'], text=True)
    output.write_text(select_rules(llvm, set(VOLUME_ABI)), encoding='utf-8')
    optimized = subprocess.check_output([*compiler, '-x', 'ir', '-S', '-emit-llvm', output, '-o', '-'], text=True)
    check_volume_provider(optimized)
    output.write_text(optimized, encoding='utf-8')
    return output

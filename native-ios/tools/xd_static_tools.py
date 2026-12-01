"""XD静的生成に使うコンパイラーとリンク診断のコマンド。"""
import os
from pathlib import Path
import shlex
import subprocess


def legacy_llvm(root):
    return root / 'tools/windows/msys64/llvm-mingw/bin'


def compiler(root, override=None):
    command = override or os.environ.get('COLO_CLANG')
    if command:
        return shlex.split(command)
    return [str(legacy_llvm(root) / 'clang-19.exe') if os.name == 'nt' else 'clang']


def compiler_include(clang):
    include = os.environ.get('COLO_CLANG_INC')
    if include:
        return Path(include)
    resource = subprocess.check_output([*clang, '--no-default-config', '-print-resource-dir'], text=True)
    return Path(resource.strip()) / 'include'


def linker(root, override=None):
    if override:
        return shlex.split(override)
    if os.name == 'nt':
        return [str(legacy_llvm(root) / 'ld.lld.exe'), '-flavor', 'darwin']
    return ['ld64.lld']

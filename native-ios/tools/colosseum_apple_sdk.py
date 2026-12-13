"""AppleのiPhone SDKを選び、厳格リンクの診断から未解決と重複を数える。"""
import json
import re
import subprocess
from pathlib import Path


APPLE_LD = ('xcrun', '--sdk', 'iphoneos', 'ld')
UNDEFINED_SYMBOL = re.compile(r'^\s*"([^"\n]+)", referenced from:[^\n]*$', re.M)
DUPLICATE_SYMBOL = re.compile(r"^(?:ld: )?duplicate symbol ['\"]([^'\"\n]+)['\"] in:[^\n]*$", re.M)
ENTRY_REFERENCE = re.compile(r'^\s+_colo_game_main(?:\+0x[0-9a-fA-F]+)? in\s', re.M)
UNDEFINED_SUMMARY = re.compile(r'ld: (?:symbol\(s\)|symbols?) not found(?: for architecture \S+)?')
DUPLICATE_SUMMARY = re.compile(r'ld: \d+ duplicate symbols?(?: for architecture \S+)?')


def sdk_link_options(sdk):
    scope = ['xcrun', '--sdk', 'iphoneos']
    sdk = Path(sdk).resolve()
    configured = Path(subprocess.check_output([*scope, '--show-sdk-path'], text=True).strip()).resolve()
    if sdk != configured or not (sdk / 'usr/lib/libSystem.tbd').is_file():
        raise ValueError('Xcodeが選択したiPhone実機SDKとlibSystemが必要です')
    sdk_version = subprocess.check_output([*scope, '--show-sdk-version'], text=True).strip()
    if not re.fullmatch(r'\d+(?:\.\d+){1,2}', sdk_version):
        raise ValueError('iPhone SDKのバージョンを確認できません')
    return sdk_version, ['-syslibroot', str(sdk), '-lSystem', '-no_adhoc_codesign']


def build_apple_media(core, output, *, input_provider, renderer_host=None):
    compiler = ['xcrun', '--sdk', 'iphoneos', 'clang', '-arch', 'arm64', '-mios-version-min=17.4',
                '-O2', '-DORRE_RUNTIME_BUILD', '-I', str(core)]
    audio = output / 'xd_ai_apple.o'
    subprocess.run([*compiler, '-std=c11', '-c', core / 'xd_ai_apple.c', '-o', audio], check=True)
    objects, options = [audio], ['-framework', 'AudioToolbox']
    if input_provider:
        gamepad = output / 'xd_pad_apple.o'
        subprocess.run([*compiler, '-fobjc-arc', '-c', core / 'xd_pad_apple.m', '-o', gamepad], check=True)
        objects.append(gamepad)
        options += ['-lobjc', '-framework', 'Foundation', '-framework', 'GameController', '-framework', 'CoreHaptics']
    if renderer_host:
        bundle = output / 'renderer-bundle.o'
        subprocess.run([*compiler, '-std=gnu11', '-DCOLO_XD=0', '-c', renderer_host / 'bundle.c', '-o', bundle],
                       check=True)
        objects.append(bundle)
    return objects, options


def metal_archive(directory):
    directory = directory.resolve()
    manifest = json.loads((directory / 'renderer-targets.json').read_text(encoding='utf-8'))
    archive = Path(manifest['library']).resolve()
    if archive.name != 'libsms_gx.a' or not archive.is_relative_to(directory) or not archive.is_file():
        raise ValueError('固定Metalアーカイブの出力先が一致しません')
    shader_dir = directory / '_vkdeps/glslang-build'
    shader_libraries = sorted(shader_dir.rglob('*.a'))
    required = {'libglslang.a', 'libSPIRV.a', 'libglslang-default-resource-limits.a'}
    if not required <= {path.name for path in shader_libraries}:
        raise ValueError('固定シェーダー依存のライブラリーが足りません')
    if any(not path.resolve().is_relative_to(shader_dir) for path in shader_libraries):
        raise ValueError('固定シェーダーの出力先が一致しません')
    return archive, shader_libraries


def parse_apple_diagnostics(log, returncode):
    undefined = list(UNDEFINED_SYMBOL.finditer(log))
    duplicates = sorted(set(DUPLICATE_SYMBOL.findall(log)))
    names = sorted({match[1] for match in undefined})
    direct = set()
    for index, match in enumerate(undefined):
        end = undefined[index + 1].start() if index + 1 < len(undefined) else len(log)
        if ENTRY_REFERENCE.search(log, match.end(), end):
            direct.add(match[1])

    other = []
    for line in log.splitlines():
        if line.startswith('ld: warning:'):
            if 'ignoring file' in line:
                other.append(line)
        elif line.startswith('ld:'):
            if not ((names and UNDEFINED_SUMMARY.fullmatch(line)) or
                    (duplicates and (DUPLICATE_SUMMARY.fullmatch(line) or DUPLICATE_SYMBOL.fullmatch(line)))):
                other.append(line)
        elif re.match(r'^(?:[\w-]+: )?error: ', line):
            other.append(line)
    if other or bool(returncode) != bool(names or duplicates):
        raise RuntimeError('Apple ldの厳格リンク診断を分類できませんでした: ' + '\n'.join(other or log.splitlines())[-1600:])
    return {'exit_code': returncode, 'undefined_count': len(names), 'duplicate_count': len(duplicates),
            'undefined_symbols': names, 'duplicate_symbols': duplicates, 'direct_entry_dependencies': sorted(direct)}

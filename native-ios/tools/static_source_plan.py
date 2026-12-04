"""固定版の上流Ninjaから、静的変換の単位とシンボル表を読み取る。"""
import re


def source_plan(build):
    units, current = [], None
    for line in (build / 'build.ninja').read_text(encoding='utf-8-sig').splitlines():
        match = re.match(r'^build (.*?): ir (.*?) \|', line)
        if line.startswith('build '):
            current = None
        if match:
            current = {'source': match[2].replace('$:', ':').replace('$ ', ' ')}
            units.append(current)
        elif current is not None and line.startswith('  ') and ' = ' in line:
            key, value = line.lstrip().split(' = ', 1)
            current[key] = value.replace('$$', '$')
    return units

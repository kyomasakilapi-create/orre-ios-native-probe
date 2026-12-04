"""固定版GC6E01のGSres呼出しをネイティブRELの入口へ接続する。"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess

from xd_static_tools import compiler


UNIT = 'game_gs_range_8017F3F8_middle'
LOAD = re.compile(r'(^define dso_local ptr @fn_8017F484\(i32 noundef %group, i32 noundef %handle, '
                  r'i32 noundef %size\) #0 \{\n)(.*?)(^\})', re.M | re.S)
UNLOAD = re.compile(r'(^define dso_local i32 @fn_8017F6B4\(ptr noundef %unused, i32 noundef %group, '
                    r'i32 noundef %handle\) #0 \{\n)(.*?)(^\})', re.M | re.S)
LINK_CALL = re.compile(r'^  %(call15|call26|call29) = call i32 @OSLink\(ptr noundef (%info14|%info25|%info28), '
                       r'ptr noundef %\d+\) #2$', re.M)


def adapt_rel_resources(text):
    loads, unloads = list(LOAD.finditer(text)), list(UNLOAD.finditer(text))
    if len(loads) != 1 or len(unloads) != 1 or text.count('@OSLink(') != 4 or text.count('@fn_8009EFE4(') != 2:
        raise ValueError('固定版GC6E01のREL読込・解放の呼出し位置が一致しません')
    load, unload = loads[0], unloads[0]
    calls = LINK_CALL.findall(load[2])
    if calls != [('call15', '%info14'), ('call26', '%info25'), ('call29', '%info28')] or any(
            len(re.findall(r'%' + result + r'(?![-\w.$])', load[2])) != 1 for result, _ in calls):
        raise ValueError('原作のOSLink呼出しと未使用の戻り値を照合できません')
    if (unload[2].count('call ptr @GSresGetResource('), unload[2].count('call i32 @fn_8009EFE4('),
            unload[2].count('call ptr @colo_fn(')) != (1, 1, 1) or not unload[2].endswith('  ret i32 1\n'):
        raise ValueError('原作の解放コールバックを照合できません')

    load_body = LINK_CALL.sub(lambda call: f'  call void @orre_gc6e01_rel_require_resource(ptr {call[2]}, '
                                         'i32 %size, i32 %group, i32 %handle)', load[2])
    release_body = ('entry:\n'
                    '  %orre.resource = call ptr @GSresGetResource(i32 noundef %group, i32 noundef %handle) #2\n'
                    '  %orre.released = call i32 @orre_gc6e01_rel_release_resource(ptr %orre.resource, '
                    'i32 %group, i32 %handle)\n'
                    '  ret i32 %orre.released\n')
    text = UNLOAD.sub(lambda block: block[1] + release_body + block[3], text, count=1)
    text = LOAD.sub(lambda block: block[1] + load_body + block[3], text, count=1)
    text, count = re.subn(r'^declare dso_local i32 @OSLink\(ptr noundef, ptr noundef\) #1$',
                          'declare void @orre_gc6e01_rel_require_resource(ptr, i32, i32, i32)', text, flags=re.M)
    text, releases = re.subn(r'^declare dso_local i32 @fn_8009EFE4\(ptr noundef\) #1$',
                             'declare i32 @orre_gc6e01_rel_release_resource(ptr, i32, i32)', text, flags=re.M)
    if (count, releases) != (1, 1):
        raise ValueError('固定版GC6E01のOSLink宣言を照合できません')
    return text


def build(root, output, clang=None):
    root, output = root.resolve(), output.resolve()
    prepared = root / 'build/native-ios-colosseum-link-prepared'
    manifest = json.loads((prepared / 'manifest.json').read_bytes())
    row, = (item for item in manifest['単位別'] if item['単位'] == UNIT)
    audited = root / 'build/native-ios-colosseum-audit'
    obj = (root / row['オブジェクト']).resolve()
    expected = (prepared if row['変更あり'] else audited) / UNIT / 'ios.o'
    if obj != expected or hashlib.sha256(obj.read_bytes()).hexdigest() != row['SHA256']:
        raise ValueError('GC6E01のREL呼出し提供元と準備済みオブジェクトが一致しません')
    data = obj.with_suffix('.ll').read_bytes()
    if hashlib.sha256(data).hexdigest() != row['生成IRのSHA256']:
        raise ValueError('GC6E01のREL接続前のIRハッシュが一致しません')
    output.mkdir(parents=True, exist_ok=True)
    ir, replacement = output / (UNIT + '.ll'), output / (UNIT + '.o')
    ir.write_text(adapt_rel_resources(data.decode('utf-8')), encoding='utf-8')
    subprocess.run([*compiler(root, clang), '--no-default-config', '--target=arm64-apple-ios17.4.0', '-O2',
                    '-Wno-override-module', '-ffp-contract=off', '-fno-stack-protector', '-c', ir, '-o', replacement],
                   check=True)
    print('GC6E01: 固定版REL読込3箇所・解放1箇所をiOS arm64向けに変換')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--clang')
    args = parser.parse_args()
    build(args.root, args.output, args.clang)

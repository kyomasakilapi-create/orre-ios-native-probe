"""自作SDK基盤と固定版Zstandardだけを、iPhone向け静的ライブラリーへまとめる。"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
from symbol_bindings import parse_signature


BATTLE_GAMEPLAY = frozenset(('colo_infinite_tms', 'colo_exp_all_passes', 'colo_exp_all_begin',
                             'colo_exp_all_gain', 'colo_exp_all_note', 'colo_exp_all_says',
                             'colo_exp_all_bars', 'colo_exp_all_levelup_skip'))


def check_gameplay_abi(inputs, implementations):
    signatures = {}
    prefix = re.compile(r'@(' + '|'.join(sorted(BATTLE_GAMEPLAY)) + r')\(')
    for text in implementations:
        for line in text.splitlines():
            if line.startswith('define ') and prefix.search(line):
                name, signature = parse_signature(line)
                if name in signatures:
                    raise ValueError(f'戦闘拡張の実装が重複しています: {name}')
                signatures[name] = signature
    if signatures.keys() != BATTLE_GAMEPLAY:
        raise ValueError('戦闘拡張の提供元が不足しています')
    seen = set()
    if len(inputs) != 552:
        raise ValueError('戦闘拡張のABI照合には原作552単位が必要です')
    for path in inputs:
        for line in path.read_text(encoding='utf-8').splitlines():
            if prefix.search(line):
                name, signature = parse_signature(line)
                if line.startswith('define ') or name not in signatures or signature != signatures[name]:
                    raise ValueError(f'{path.parent.name}: 戦闘拡張のABIと提供元が一致しません: {name}')
                seen.add(name)
    if seen != BATTLE_GAMEPLAY:
        raise ValueError('戦闘拡張の呼出元が不足しています')


def build(native,zstd,output,fifo_headers=None,gameplay_audit=None):
    if sys.platform!='darwin': raise RuntimeError('iPhone SDKがあるMacで実行してください')
    native,zstd,output=map(lambda p:Path(p).resolve(),(native,zstd,output)); output.mkdir(parents=True,exist_ok=True)
    objects=output/'objects'; objects.mkdir(exist_ok=True)
    sdk=subprocess.check_output(['xcrun','--sdk','iphoneos','--show-sdk-path'],text=True).strip()
    clang=subprocess.check_output(['xcrun','--sdk','iphoneos','--find','clang'],text=True).strip()
    sources=[native/'core'/f'{n}.c' for n in ['guest_window','guest_access','runtime_core','host_clock','dvd_services','function_dispatch','extra_image','disc_reader','thread_stack','native_thread','os_threads','os_context','os_alarm','video','xfb','gx_copy','gx_geometry']]
    sources += sorted((zstd/'lib/common').glob('*.c'))+sorted((zstd/'lib/decompress').glob('*.c'))
    extra_includes=[]
    gameplay_sources = {}
    if fifo_headers:
        ext=Path(fifo_headers).resolve()/'ext'
        for path in ('port_headers/port_include','sms_gx/port_include','sms_gx/include','dolphin_sdk/include'):
            extra_includes+=['-isystem',ext/path]
        sources += [native/'renderer-check'/f'{name}.cpp' for name in ('xd_fifo','xd_fifo_sdk','guest_bridge')]
        sources += [native/'core'/name for name in ('guest_stack.c','guest_stack_arm64.S')]
    if gameplay_audit:
        if not fifo_headers:
            raise ValueError('戦闘拡張には固定版のポート作業コピーが必要です')
        port = Path(fifo_headers).resolve()
        upstream = port/'host/gameplay.c'
        gameplay_sources = {
            upstream: ['-fno-builtin', '-DCOLO_XD=1', '-Dcolo_exp_all_gain=orre_upstream_exp_all_gain',
                       '-Dcolo_exp_all_note=orre_upstream_exp_all_note'],
            native/'core/xd_gameplay_bridge.c': [],
        }
        expected = json.loads((native.parent/'cloud/dependencies.lock.json').read_text(encoding='utf-8'))
        commit = next(row['commit'] for row in expected['repositories'] if row['path']=='repos/pokemon-colosseum')
        if subprocess.check_output(['git','-C',str(port),'rev-parse','HEAD'],text=True).strip()!=commit:
            raise ValueError('戦闘拡張の固定版が一致しません')
        subprocess.run(['git','-C',str(port),'diff','--quiet','HEAD','--','host'],check=True)
        sources += [*gameplay_sources, native/'renderer-check/host_compat.cpp']
    rows=[]; files=[]
    def run(command):
        r=subprocess.run(list(map(str,command)),capture_output=True,text=True,encoding='utf-8',errors='replace',timeout=90)
        if r.returncode: raise RuntimeError(r.stdout+r.stderr)
        return r.stdout
    gameplay_ir = []
    for source in sources:
        name=source.parent.name+'_'+source.stem+'.o'; obj=objects/name
        flags=['-Wall','-Wextra','-Werror'] if source.parent.name=='core' else []
        flags += {'.cpp':['-std=c++17',*extra_includes],'.c':['-std=c11'],'.S':[]}[source.suffix]
        command = [clang,'-arch','arm64','-isysroot',sdk,'-miphoneos-version-min=17.4','-O2',
             '-DORRE_RUNTIME_BUILD','-DZSTD_DISABLE_ASM','-DZSTD_LEGACY_SUPPORT=0','-Wno-deprecated-declarations',
             *flags,*gameplay_sources.get(source,[]),'-I'+str(native/'core'),'-I'+str(zstd/'lib')]
        if source in gameplay_sources:
            gameplay_ir.append(run([*command,'-S','-emit-llvm',source,'-o','-']))
        run([*command,'-c',source,'-o',obj])
        files.append(obj)
        rows.append({'名前':name,'SHA256':hashlib.sha256(obj.read_bytes()).hexdigest(),
                     'ソース':(source.relative_to(native).as_posix() if source.is_relative_to(native)
                               else 'port/host/gameplay.c' if source in gameplay_sources
                               else 'zstd/lib/'+source.parent.name+'/'+source.name),
                     'ソースSHA256':hashlib.sha256(source.read_bytes()).hexdigest()})
    if gameplay_audit:
        check_gameplay_abi(sorted(Path(gameplay_audit).glob('*/ios.ll')), gameplay_ir)
    library=output/'libOrreRuntime.a'
    run(['xcrun','libtool','-static','-o',library,*files])
    symbols=sorted({line for line in run(['xcrun','nm','-gUj',library]).splitlines() if re.fullmatch(r'_[\w.$]+',line)})
    report={'対象':'自作の協調OSスレッド・アラーム・文脈情報・VI通知・XFB色変換・EFBコピー・頂点列読取と固定版Zstandard。ゲーム処理の実行権は常に一つ。ゲーム本体とROMは含まない',
            'CPU':'arm64','プラットフォーム':'iOS','最低OS':'17.4','SHA256':hashlib.sha256(library.read_bytes()).hexdigest(),
            'バイト数':library.stat().st_size,'オブジェクト':rows,'定義シンボル':symbols,'XD FIFOアダプター':bool(fifo_headers),
            '戦闘拡張の型照合済み関数':sorted(BATTLE_GAMEPLAY) if gameplay_audit else [],
            '制限':'頂点列は位置と色、NOPと基本プリミティブのみ。CP/BP/XF、原作の行列/TEV/テクスチャーは未対応。EFBコピーは等倍・非AA・ガンマ1.0・プログレッシブに限定。BT.601色変換はソフトウェア方針。実機の全画素形式・丸めは未再現。VIは公称周期の通知と基本バッファー切替まで。物理走査線、3D/GX描画、非協調の割り込み、PowerPC機械レジスター再現、OSCancelThread、優先度継承、音声・入力・保存・ゲーム起動は未実装。標準SDK/libC参照は最終アプリのリンクで解決する'}
    (output/'runtime-manifest.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    shutil.copyfile(native/'LICENSE',output/'LICENSE'); shutil.copyfile(zstd/'ZSTD_LICENSE.txt',output/'ZSTD_LICENSE.txt')
    print(json.dumps({k:v for k,v in report.items() if k not in ('オブジェクト','定義シンボル')},ensure_ascii=False,indent=2))


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for name in ['native','zstd','output']:p.add_argument('--'+name,required=True)
    p.add_argument('--fifo-headers', help='固定版ポートのSDKヘッダーを使ってXD FIFOアダプターも加える')
    p.add_argument('--gameplay-audit', help='固定版の戦闘拡張を追加し、原作IRとABIを照合する')
    a=p.parse_args();build(a.native,a.zstd,a.output,a.fifo_headers,a.gameplay_audit)

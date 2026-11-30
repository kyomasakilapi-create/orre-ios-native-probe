"""既存描画部の未変更版とiOS適応版をコンパイル・厳格リンクで比較する。実行/公開はしない。"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
from fetch_metal_renderer import fetch

def check(source,output,adapt_only=False):
    if sys.platform!='darwin': raise RuntimeError('iPhone SDKがあるMacで実行してください')
    source=Path(source).resolve(); output=Path(output).resolve(); output.mkdir(parents=True,exist_ok=True)
    native=Path(__file__).resolve().parents[1]; pins=fetch(source)
    logs=output/'private-logs'; logs.mkdir(exist_ok=True)
    records=[]
    def run(command,name,timeout=600):
        print(name+'を実行しています。',flush=True)
        p=subprocess.run(list(map(str,command)),stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=timeout)
        (logs/(name+'.log')).write_bytes(p.stdout)
        lines=p.stdout.decode('utf-8',errors='replace').splitlines()
        errors=[line.strip() for line in lines if 'error:' in line.lower() or 'undefined symbol' in line.lower() or 'duplicate symbol' in line.lower()]
        for index,line in enumerate(lines):
            if 'undefined symbols for architecture' in line.lower() or 'duplicate symbol' in line.lower():
                errors.extend(lines[index:index+100]); break
        errors=list(dict.fromkeys(errors))
        # 診断だけを公開ログへ出す。元ソースやライブラリーはアップロードしない。
        for line in errors[:110]: print(line[:500],flush=True)
        records.append({'工程':name,'終了コード':p.returncode,'診断':errors[:120]})
        return p.returncode
    def build(label):
        directory=source/('build-'+label)
        generator='Ninja' if shutil.which('ninja') else 'Unix Makefiles'
        result=run(['cmake','-S',native/'renderer-check','-B',directory,'-G',generator,
                    '-DCMAKE_SYSTEM_NAME=iOS','-DCMAKE_OSX_SYSROOT=iphoneos','-DCMAKE_OSX_ARCHITECTURES=arm64',
                    '-DCMAKE_OSX_DEPLOYMENT_TARGET=17.4','-DCMAKE_BUILD_TYPE=Release','-DCMAKE_EXPORT_COMPILE_COMMANDS=ON',
                    '-DCMAKE_C_COMPILER='+subprocess.check_output(['xcrun','--sdk','iphoneos','--find','clang'],text=True).strip(),
                    '-DCMAKE_CXX_COMPILER='+subprocess.check_output(['xcrun','--sdk','iphoneos','--find','clang++'],text=True).strip(),
                    '-DORRE_RENDERER_SOURCE='+str(source),'-DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED=NO'],label+'-構成',180)
        if not result: result=run(['cmake','--build',directory,'--parallel','3','--',*(['-k','0'] if generator=='Ninja' else ['-k'])],label+'-ビルド',720)
        return directory,result
    baseline_code=None
    if not adapt_only: _,baseline_code=build('変更前')
    patches=[]
    def patch(relative,old,new):
        path=source/relative; text=path.read_text(encoding='utf-8')
        previous=next((row for row in patches if row['ファイル']==relative),None)
        expected=previous['変更後SHA256'] if previous else pins['ファイル'][relative]['SHA256']
        if hashlib.sha256(path.read_bytes()).hexdigest()!=expected or text.count(old)!=1: raise ValueError('固定ソースの変更位置が一致しません: '+relative)
        path.write_text(text.replace(old,new),encoding='utf-8',newline='\n')
        if previous: previous['変更後SHA256']=hashlib.sha256(path.read_bytes()).hexdigest()
        else: patches.append({'ファイル':relative,'変更前SHA256':expected,'変更後SHA256':hashlib.sha256(path.read_bytes()).hexdigest()})
    patch('ext/sms_gx/src/gx_platform.cpp','#include <SDL_metal.h>','#ifdef SMS_GX_HAVE_SDL2\n#include <SDL_metal.h>\n#endif')
    patch('ext/sms_gx/src/gx_platform.cpp','int GXPC_GameInputBlocked(void) { return menuVisible(); }',
          'int GXPC_GameInputBlocked(void) {\n#ifdef SMS_GX_HAVE_SDL2\n    return menuVisible();\n#else\n    return 0; // SDLなしではデスクトップメニューは存在しない。\n#endif\n}')
    patch('ext/sms_gx/src/mtl/glmtl_impl.h','#include <GL/glcorearb.h>','#include <GL/glcorearb.h>\n#include <TargetConditionals.h>')
    patch('ext/sms_gx/src/mtl/glmtl_device.mm','#include <objc/objc-runtime.h>','#include <objc/runtime.h>')
    patch('ext/sms_gx/src/mtl/glmtl_device.mm','    if (s_layer) s_layer.displaySyncEnabled = s_vsync != 0;',
          '#if TARGET_OS_OSX\n    if (s_layer) s_layer.displaySyncEnabled = s_vsync != 0;\n#endif // iOSの表示周期はホストの画面側で制御する。')
    patch('ext/sms_gx/src/mtl/glmtl_shader.mm','        o.platform = spirv_cross::CompilerMSL::Options::macOS;',
          '#if TARGET_OS_IPHONE\n        o.platform = spirv_cross::CompilerMSL::Options::iOS;\n#else\n        o.platform = spirv_cross::CompilerMSL::Options::macOS;\n#endif')
    patch('host/bundle.c','#include "colo.h"','#include "bundle_compat.h"')
    adapted,adapted_code=build('iOS適応')
    targets=json.loads((adapted/'renderer-targets.json').read_text(encoding='utf-8'))
    library=Path(targets['library']).resolve(); executable=Path(targets['executable']).resolve()
    if not library.is_relative_to(adapted) or not executable.is_relative_to(adapted): raise RuntimeError('生成物の場所がビルド領域外です')
    objects=[]
    if library.exists():
        listing=subprocess.check_output(['xcrun','ar','-t',str(library)],text=True).splitlines(); objects=[name for name in listing if name.endswith('.o')]
    if not adapted_code:
        data=executable.read_bytes(); assert struct.unpack_from('<II',data)==(0xfeedfacf,0x100000c)
        load_commands=subprocess.check_output(['xcrun','vtool','-show-build',str(executable)],text=True)
        if not re.search(r'platform\s+IOS\b',load_commands): raise RuntimeError('iOS実機用の指定ではありません')
    report={'段階':'既存sms_gxのMetal描画部をiPhone SDKでコンパイル・厳格リンクする検証','固定コミット':pins['固定コミット'],
            '固定ソースファイル数':len(pins['ファイル']),'依存アーカイブ':pins['依存アーカイブ'],
            'CPU':'arm64','対象':'iOS実機','最低OS':'17.4','変更前終了コード':baseline_code,'iOS適応後終了コード':adapted_code,
            '変更前の参照':'今回は再実行せず、同じ固定ソースの先行実行46421447333を参照' if adapt_only else '今回実行',
            '適応':patches,'工程結果':records,'ライブラリー生成':library.exists(),'オブジェクト数':len(objects),
            'ホスト互換層':'既存host/sms_compat.cと同じsinf/cosfのホストlibm接続と、32bitポインター違反時の診断・停止。GDのDCFlushRangeは実際の描画キャッシュ無効化へ接続。素材バンドルは上流host/bundle.cの実読取処理を使い、仮の成功や未解決の無視は使わない',
            'ライブラリーSHA256':hashlib.sha256(library.read_bytes()).hexdigest() if library.exists() else None,
            '実行ファイルSHA256':hashlib.sha256(executable.read_bytes()).hexdigest() if executable.exists() else None,
            '生成物配置':'CMakeのTARGET_FILEから取得。.app内の実行ファイルにも対応',
            '厳格リンク成功':not adapted_code,'実機GPU実行':'未実施。ライブラリー/実行ファイルを配布せず、今回はビルド検証だけ',
            '未接続':'UIKit/CAMetalLayerへの表示、原作32bitメモリーとの接続、OS/音声/操作/保存と全ゲーム起動',
            'ライセンス':'上流移植本体とsms_gxの包括許諾は未確認。今回の公開成果物は独自の診断JSONと説明のみ。元ソース・生成バイナリー・ROM・Apple SDKは含めない'}
    (output/'metal-renderer-report.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    summary='既存Metal描画部のiPhone SDK検証\n変更前終了コード：'+str(baseline_code)+'\niOS適応後終了コード：'+str(adapted_code)+'\nオブジェクト数：'+str(len(objects))+'\n実機でのGPU実行・ゲーム起動は未確認。元ソースと生成バイナリーは公開しません。\n'
    (output/'検証結果_日本語.txt').write_text(summary,encoding='utf-8'); print(summary,flush=True)
    return adapted_code==0

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__); p.add_argument('--source',required=True); p.add_argument('--output',required=True)
    p.add_argument('--adapt-only',action='store_true')
    a=p.parse_args(); sys.exit(0 if check(a.source,a.output,a.adapt_only) else 1)

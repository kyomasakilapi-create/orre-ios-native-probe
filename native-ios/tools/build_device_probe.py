"""本人専用0.12.0を厳格リンクし、診断だけを公開する。IPAをアップロードしない。"""
import argparse
import hashlib
import json
from pathlib import Path
import plistlib
import shutil
import struct
import subprocess
import sys
import zipfile

def build(source,output,renderer_report):
    if sys.platform!='darwin': raise RuntimeError('MacとXcodeが必要です')
    native=Path(__file__).resolve().parents[1]; source=Path(source).resolve(); output=Path(output).resolve(); output.mkdir(parents=True,exist_ok=True)
    validated=json.loads(Path(renderer_report).read_text(encoding='utf-8'))
    if not validated['成功'] or validated['GPU実行検査数']!=42: raise RuntimeError('GPU実行の成功記録が必要です')
    pins=json.loads((native/'tools/metal-renderer-pins.json').read_text())
    patches={row['ファイル']:row['変更後SHA256'] for row in validated['適応']}
    for name,row in pins['ファイル'].items():
        if hashlib.sha256((source/name).read_bytes()).hexdigest()!=patches.get(name,row['SHA256']): raise RuntimeError('適応後ソースが不一致: '+name)
    records=[]; logs=output/'private-logs'; logs.mkdir(exist_ok=True)
    def run(command,name,timeout=900):
        print(name+'を実行しています。',flush=True)
        p=subprocess.run(list(map(str,command)),stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=timeout)
        (logs/(name+'.log')).write_bytes(p.stdout)
        text=p.stdout.decode('utf-8',errors='replace'); lines=text.splitlines()
        for index,line in enumerate(lines):
            if 'error:' in line.lower() or 'cmake error' in line.lower() or 'undefined symbols' in line.lower() or 'duplicate symbol' in line.lower(): print('\n'.join(lines[index:index+25]),flush=True)
        records.append({'工程':name,'終了コード':p.returncode})
        if p.returncode:
            print('\n'.join(lines[-60:]),flush=True)
            raise RuntimeError(name+'に失敗しました')
        return text
    work=source/'device-private'; work.mkdir(exist_ok=True)
    port=work/'port'; subset=work/'subset'; zstd=work/'zstd'
    run([sys.executable,native/'tools/fetch_befix.py','--port-root',port],'固定変換器取得',120)
    run([sys.executable,native/'tools/fetch_game_subset.py','--output',subset],'限定MITソース取得',120)
    run([sys.executable,native/'tools/fetch_zstd.py','--output',zstd],'Zstandard取得',120)
    run([sys.executable,native/'tools/build_disc_library.py','--native',native,'--zstd',zstd,'--output',work/'disc'],'Mac読取ライブラリー')
    core_result=run([sys.executable,native/'tools/check_complete_probe.py','--port',port,'--subset',subset,'--library',work/'disc/libdisc_reader.dylib'],'既存965項目の統合実行')
    print(core_result,flush=True)
    directory=work/'ios-app'
    run(['cmake','-S',native,'-B',directory,'-G','Xcode','-DCMAKE_SYSTEM_NAME=iOS','-DCMAKE_OSX_SYSROOT=iphoneos',
         '-DCMAKE_OSX_ARCHITECTURES=arm64','-DCMAKE_OSX_DEPLOYMENT_TARGET=17.4','-DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED=NO',
         '-DORRE_PORT='+str(port),'-DORRE_GAME_SUBSET='+str(subset),'-DORRE_ZSTD='+str(zstd),
         '-DORRE_CLANG='+subprocess.check_output(['xcrun','--find','clang'],text=True).strip(),
         '-DORRE_INTEGRATED_RENDERER=ON','-DORRE_RENDERER_SOURCE='+str(source)],'統合iPhone構成',180)
    run(['cmake','--build',directory,'--target','OrreNativeProbe','--config','Release','--parallel','3'],'統合iPhoneビルド')
    app=directory/'Release-iphoneos/OrreNativeProbe.app'
    info=plistlib.loads((app/'Info.plist').read_bytes())
    assert info['CFBundleShortVersionString']=='0.12.0' and info['CFBundleVersion']=='15' and info['CFBundleIdentifier']=='dev.orre.nativeprobe'
    data=(app/info['CFBundleExecutable']).read_bytes()
    assert struct.unpack_from('<IIII',data)==(0xfeedfacf,0x100000c,0,2)
    count,size=struct.unpack_from('<II',data,16); at=32; ios=False
    for _ in range(count):
        command,length=struct.unpack_from('<II',data,at); assert length>=8 and at+length<=32+size
        assert command!=0x1d, '署名済みの生成物は受け付けない'
        if command==0x19:
            maxp,initp=struct.unpack_from('<ii',data,at+56); assert not(initp&2 and initp&4),'書込/実行兼用領域を拒否'
        if command==0x32: ios=struct.unpack_from('<I',data,at+8)[0]==2
        at+=length
    assert ios
    symbols=subprocess.check_output(['xcrun','nm','-gUj',str(app/info['CFBundleExecutable'])],text=True).splitlines()
    for name in ['_orre_existing_gpu_test','_orre_sms_GXBegin','_GXBegin','_orre_guest_base','_OBJC_CLASS_$_OrreExistingRendererView']: assert name in symbols,name
    notices={'DOLPHIN_SDK_LICENSE.txt':source/'ext/dolphin_sdk/LICENSE','PORT_HEADERS_LICENSE.txt':source/'ext/port_headers/LICENSE'}
    khronos=work/'KHRONOS_GL_NOTICE.txt'
    blocks=[]
    for name in ('GL/glcorearb.h','KHR/khrplatform.h'):
        header=(source/'ext/sms_gx/third_party'/name).read_text(encoding='utf-8')
        blocks.append('/*'+header.split('/*',1)[1].split('*/',1)[0]+'*/\n')
    khronos.write_text('\n'.join(blocks),encoding='utf-8')
    notices['KHRONOS_GL_NOTICE.txt']=khronos
    for name,pattern in [('GLSLANG_LICENSE.txt','_vkdeps/glslang-15.0.0.tar.gz.d/*/LICENSE.txt'),('SPIRV_CROSS_LICENSE.txt','_vkdeps/spirv-cross-1.3.296.0.tar.gz.d/*/LICENSE')]:
        matches=list(directory.glob(pattern)); assert len(matches)==1; notices[name]=matches[0]
    for name,path in notices.items(): shutil.copyfile(path,app/name)
    provenance={'固定ソース':pins['固定コミット'],'公開範囲':'この生成アプリは本人専用。公開リポジトリ/公開成果物へは保存しない','許諾':'上流本体/sms_gxの包括許諾は未確認。個別依存の許諾文を同梱','原作ROM':'含まない。runtime_fixture.isoは自作の合成試験用データ'}
    (app/'RENDERER_PROVENANCE_日本語.json').write_text(json.dumps(provenance,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    package=work/'package'; payload=package/'Payload'; payload.mkdir(parents=True,exist_ok=True); shutil.copytree(app,payload/app.name)
    ipa=work/'OrreNativeProbe-0.12.0-unsigned.ipa'
    run(['ditto','-c','-k','--keepParent',payload,ipa],'本人専用IPA生成',120)
    with zipfile.ZipFile(ipa) as archive:
        assert archive.testzip() is None
        assert not any(name.lower().endswith(('.mobileprovision','.p12','.mobiledevicepairing','.rvz')) or '/_CodeSignature/' in name for name in archive.namelist())
    report={'段階':'工程18。既存Metal描画部を本人専用iPhone検証アプリへ統合','成功':True,'版':'0.12.0','ビルド番号':'15','バンドルID':'dev.orre.nativeprobe',
            'CPU/対象':'arm64/iOS実機','署名':'未署名。Apple認証情報なし','書込実行兼用セグメント':False,
            '既存基盤の実行':core_result.strip(),'既存Metal GPU試験':42,'メモリー接続試験':54,
            '新規UI':'既存Metalで描画を検証。画素検証後に独立したCAMetalLayerへ三角形を表示する',
            'IPAバイト数':ipa.stat().st_size,'IPA SHA256':hashlib.sha256(ipa.read_bytes()).hexdigest(),'実行ファイルSHA256':hashlib.sha256(data).hexdigest(),
            '同梱許諾文':sorted(notices),'工程結果':records,'IPA公開':False,'配布':'未設定。診断だけを公開し、生成IPAを公開成果物へ含めない',
            '未確認':'iPhone実機での新規GPU試験とUIKit表示。原作GX/FIFO・タイトル/全ゲーム起動・音声・操作・保存・日本語パック統合'}
    (output/'device-build-report.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print('本人専用0.12.0のビルドとIPA検査に成功しました。IPAは公開していません。',flush=True)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for key in ('source','output','renderer-report'): p.add_argument('--'+key,required=True)
    a=p.parse_args(); build(a.source,a.output,a.renderer_report)

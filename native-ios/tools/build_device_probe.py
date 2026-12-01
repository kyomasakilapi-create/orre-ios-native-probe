"""本人専用検証アプリを厳格リンクし、診断だけを公開する。IPAをアップロードしない。"""
import argparse
import hashlib
import json
from pathlib import Path
import plistlib
import re
import shutil
import struct
import subprocess
import sys
import zipfile

def build(source,output,renderer_report,game=False,fifo=False):
    if fifo:game=True
    if sys.platform!='darwin': raise RuntimeError('MacとXcodeが必要です')
    native=Path(__file__).resolve().parents[1]; source=Path(source).resolve(); output=Path(output).resolve(); output.mkdir(parents=True,exist_ok=True)
    validated=json.loads(Path(renderer_report).read_text(encoding='utf-8'))
    if not validated['成功'] or validated['GPU実行検査数']!=42: raise RuntimeError('GPU実行の成功記録が必要です')
    version,build_number=('0.17.0','20') if fifo else ('0.13.0','16') if game else ('0.12.0','15')
    game_directory=source/'game-iOS接続';abi_directory=source/'abi-iOS接続'
    game_result=None;game_preparation=None
    fifo_result=None;fifo_preparation=None;fifo_directory=source/'fifo-iOS接続';sdk_directory=source/'fifo-sdk-iOS接続'
    if game:
        game_result=json.loads((output/'game-gx-report.json').read_text(encoding='utf-8'))
        if not game_result['成功'] or not validated.get('原作初期化GX検証数'):raise RuntimeError('原作初期化/GX実画素の成功記録が必要です')
        game_preparation=json.loads((game_directory/'game-prepare-report.json').read_text(encoding='utf-8'))
        for name,digest in game_preparation['生成ファイルSHA256'].items():
            if hashlib.sha256((game_directory/name).read_bytes()).hexdigest()!=digest:raise RuntimeError('原作GX生成物が不一致: '+name)
        abi_preparation=json.loads((abi_directory/'prepare-report.json').read_text(encoding='utf-8'))
        if hashlib.sha256((abi_directory/'gx_wrappers.cpp').read_bytes()).hexdigest()!=abi_preparation['行列ラッパー生成SHA256']:raise RuntimeError('行列ラッパー生成物が不一致')
        if fifo:
            fifo_result=json.loads((output/'fifo-report.json').read_text(encoding='utf-8'))
            results=(fifo_result['実行検査数'],fifo_result['FIFO SDK検査数'],fifo_result['FIFO通知保存検査数'])
            rejections=fifo_result['FIFO SDK拒否条件']
            if not fifo_result['成功'] or results!=(374,274,128) or len(rejections)!=10 or not all(rejections.values()):
                raise RuntimeError('FIFO/SDK通知保存の実行成功記録が必要です')
            candidates=[row for row in fifo_result['FIFO SDK生成'] if row['対象']=='arm64-apple-ios17.4.0']
            assert len(candidates)==1;fifo_preparation=candidates[0]
            assert fifo_preparation["SDK数"]==21
            assert hashlib.sha256((sdk_directory/'extra.o').read_bytes()).hexdigest()==fifo_preparation['静的オブジェクトSHA256']
            assert hashlib.sha256((fifo_directory/'extra.o').read_bytes()).hexdigest()==fifo_preparation['変換コールバックSHA256']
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
    configure=['cmake','-S',native,'-B',directory,'-G','Xcode','-DCMAKE_SYSTEM_NAME=iOS','-DCMAKE_OSX_SYSROOT=iphoneos',
         '-DCMAKE_OSX_ARCHITECTURES=arm64','-DCMAKE_OSX_DEPLOYMENT_TARGET=17.4','-DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED=NO',
         '-DORRE_PORT='+str(port),'-DORRE_GAME_SUBSET='+str(subset),'-DORRE_ZSTD='+str(zstd),
         '-DORRE_CLANG='+subprocess.check_output(['xcrun','--find','clang'],text=True).strip(),
         '-DORRE_INTEGRATED_RENDERER=ON','-DORRE_RENDERER_SOURCE='+str(source)]
    if game:configure+=['-DORRE_INTEGRATED_GAME_GX=ON','-DORRE_DEVICE_GX_ABI='+str(abi_directory),'-DORRE_DEVICE_GAME_GX='+str(game_directory)]
    if fifo:configure+=['-DORRE_INTEGRATED_FIFO=ON','-DORRE_DEVICE_FIFO='+str(fifo_directory),'-DORRE_DEVICE_FIFO_SDK='+str(sdk_directory)]
    run(configure,'統合iPhone構成',180)
    run(['cmake','--build',directory,'--target','OrreNativeProbe','--config','Release','--parallel','3'],'統合iPhoneビルド')
    app=directory/'Release-iphoneos/OrreNativeProbe.app'
    info=plistlib.loads((app/'Info.plist').read_bytes())
    assert info['CFBundleShortVersionString']==version and info['CFBundleVersion']==build_number and info['CFBundleIdentifier']=='dev.orre.nativeprobe'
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
    if game:
        for name in ('_orre_game_gx_test','_orre_game_gx_draw','_PSMTXIdentity','_orre_game_gx_extra','_orre_game_identity_address','_orre_sms_renderer_context_released'):assert name in symbols,name
        objects=list(directory.glob('build/OrreNativeProbe.build/Release-iphoneos/Objects-normal/arm64/game_gx_core.o'))
        assert len(objects)==1,'原作GX検査のオブジェクトが一意ではない'
        references=set(subprocess.check_output(['xcrun','nm','-uj',str(objects[0])],text=True).splitlines())
        overlaps=set(re.findall(r'^#define (GX\w+) orre_sms_', (native/'renderer-check/renderer_namespace.h').read_text(),re.M))
        assert not {'_'+name for name in overlaps}&references,'限定GXへの誤接続'
        assert {'_orre_sms_GXSetCopyClear','_orre_sms_GXCopyDisp','_orre_sms_GXDrawDone'}<=references,'既存描画部への参照漏れ'
        if fifo:
            for name in ('_orre_fifo_device_test','_orre_xd_fifo_test','_orre_fifo_sdk_probe','_orre_xd_GXGetFifoPtrs','_orre_xd_GXGetFifoStatus'):assert name in symbols,name
            for name in ('_orre_xd_GXSetBreakPtCallback','_orre_fifo_sdk_callback_one','_orre_xd_fifo_save','_orre_fifo_event_checks'):assert name in symbols,name
            sdk_references=set(subprocess.check_output(['xcrun','nm','-uj',str(sdk_directory/'extra.o')],text=True).splitlines())
            expected={'_'+name for name in fifo_preparation['呼出名'].values()}
            assert expected<=sdk_references and not {'_'+name for name in fifo_preparation['呼出名']} & sdk_references,'SDKのBE出力接続が不一致'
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
    if game:
        (app/'GAME_GX_PROVENANCE_日本語.json').write_text(json.dumps({'原作初期化':game_preparation,'クラウド試験':game_result['実行検査数'],
          '表示':'頂点と投影は自作。原作GSmtx初期化を再配置し、GX/FIFO/TEV/Metalの経路を通す','許諾':'原作逆コンパイル側と移植本体の包括許諾は未確認。本人専用で、原作ソース/生成物は公開しない'},ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    if fifo:
        (app/'FIFO_PROVENANCE_日本語.json').write_text(json.dumps({'SDK生成':fifo_preparation,'FIFOクラウド試験':fifo_result['実行検査数'],
          'SDKクラウド試験':fifo_result['FIFO SDK検査数'],'拒否条件':fifo_result['FIFO SDK拒否条件'],'通知保存クラウド試験':fifo_result['FIFO通知保存検査数'],
          '範囲':'自作の変換Cと合成頂点。分離FIFO/BE出力の検証で、全ゲーム関数登録表・retail callback・ゲーム起動は未実装'},ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    package=work/'package'; payload=package/'Payload'; payload.mkdir(parents=True,exist_ok=True); shutil.copytree(app,payload/app.name)
    ipa=work/('OrreNativeProbe-'+version+'-unsigned.ipa')
    run(['ditto','-c','-k','--keepParent',payload,ipa],'本人専用IPA生成',120)
    # dittoのUTF-8ファイル名にZIPフラグがない場合も、同梱物を厳密に照合する。
    allowed={'Info.plist','OrreNativeProbe','PkgInfo','runtime_fixture.iso','LICENSE','PKMN_COLOSSEUM_LICENSE.txt','ZSTD_LICENSE.txt',
             'orre_preview.metallib','DOLPHIN_SDK_LICENSE.txt','GLSLANG_LICENSE.txt','KHRONOS_GL_NOTICE.txt',
             'PORT_HEADERS_LICENSE.txt','SPIRV_CROSS_LICENSE.txt','RENDERER_PROVENANCE_日本語.json'}
    if game:allowed.add('GAME_GX_PROVENANCE_日本語.json')
    if fifo:allowed.add('FIFO_PROVENANCE_日本語.json')
    with zipfile.ZipFile(ipa,metadata_encoding='utf-8') as archive:
        assert archive.testzip() is None
        names=archive.namelist();assert len(names)==len(set(names)),'同名ZIP項目'
        actual={name for name in names if not name.endswith('/') and not name.startswith('__MACOSX/')}
        assert actual=={'Payload/OrreNativeProbe.app/'+name for name in allowed},'同梱物の過不足'
        assert not any(name.lower().endswith(('.mobileprovision','.p12','.mobiledevicepairing','.rvz')) or '/_CodeSignature/' in name for name in archive.namelist())
    report={'段階':'GX初期化・フレーム中断の本人専用iPhone検証' if fifo else '工程22。原作初期化とGX描画の本人専用iPhone検証' if game else '工程18。既存Metal描画部を本人専用iPhone検証アプリへ統合','成功':True,'版':version,'ビルド番号':build_number,'バンドルID':'dev.orre.nativeprobe',
            'CPU/対象':'arm64/iOS実機','署名':'未署名。Apple認証情報なし','書込実行兼用セグメント':False,
            '既存基盤の実行':core_result.strip(),'既存Metal GPU試験':42,'メモリー接続試験':54,
            '新規UI':'FIFOとSDK接続を検証。専用処理で記録/GP実行/BE出力を検査後、実画素を表示する' if fifo else '原作初期化とGX描画を検証。バックグラウンドの専用処理で検証後、Metalの実画素を表示する' if game else '既存Metalで描画を検証。画素検証後に独立したCAMetalLayerへ三角形を表示する',
            '原作初期化GX検査数':game_result['実行検査数'] if game else None,
            'FIFO検査数':fifo_result['実行検査数'] if fifo else None,'FIFO SDK検査数':fifo_result['FIFO SDK検査数'] if fifo else None,
            'FIFO通知保存検査数':fifo_result['FIFO通知保存検査数'] if fifo else None,'FIFO SDK数':fifo_preparation['SDK数'] if fifo else None,
            'GX接続':'新規検査オブジェクトが移植用orre_sms側へ参照し、限定GX側へ誤接続しないことをnmで照合' if game else None,
            'IPAバイト数':ipa.stat().st_size,'IPA SHA256':hashlib.sha256(ipa.read_bytes()).hexdigest(),'実行ファイルSHA256':hashlib.sha256(data).hexdigest(),
            '同梱許諾文':sorted(name for name in allowed if name=='LICENSE' or name.endswith(('LICENSE.txt','NOTICE.txt'))),
            '同梱ファイル数':len(allowed),'工程結果':records,'IPA公開':False,'配布':'未設定。診断だけを公開し、生成IPAを公開成果物へ含めない',
            '未確認':'iPhone実機での新規GPU試験とUIKit表示。原作GX/FIFO・タイトル/全ゲーム起動・音声・操作・保存・日本語パック統合'}
    (output/'device-build-report.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    print('本人専用'+version+'のビルドとIPA検査に成功しました。IPAは公開していません。',flush=True)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for key in ('source','output','renderer-report'): p.add_argument('--'+key,required=True)
    p.add_argument('--game-gx',action='store_true')
    p.add_argument('--fifo-sdk',action='store_true')
    a=p.parse_args(); build(a.source,a.output,a.renderer_report,a.game_gx,a.fifo_sdk)

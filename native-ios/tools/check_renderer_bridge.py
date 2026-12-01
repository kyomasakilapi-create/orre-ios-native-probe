"""既存描画部をUIKit・動的32bitデータ領域へ接続する。バイナリーは配布しない。"""
import argparse
import hashlib
import json
from pathlib import Path
import platform
import re
import shutil
import signal
import struct
import subprocess
import sys
from adapt_metal_renderer import adapt
from fetch_metal_renderer import fetch

def check(source,output,gpu=False,abi=False,game=False,fifo=False,sdk=False):
    if sdk:fifo=True
    if fifo:game=True
    if game: gpu=abi=True
    if sys.platform!='darwin': raise RuntimeError('MacとApple SDKで実行してください')
    native=Path(__file__).resolve().parents[1]
    source=Path(source).resolve(); output=Path(output).resolve(); output.mkdir(parents=True,exist_ok=True)
    logs=output/'private-logs'; logs.mkdir(exist_ok=True)
    pins=fetch(source); patches=adapt(source,pins,bridge=True,fifo=fifo); records=[]
    def run(command,name,timeout=900):
        print(name+'を実行しています。',flush=True)
        p=subprocess.run(list(map(str,command)),stdout=subprocess.PIPE,stderr=subprocess.STDOUT,timeout=timeout)
        (logs/(name+'.log')).write_bytes(p.stdout)
        lines=p.stdout.decode('utf-8',errors='replace').splitlines()
        diagnostic=[]
        for index,line in enumerate(lines):
            if 'error:' in line.lower() or 'undefined symbols for architecture' in line.lower() or 'duplicate symbol' in line.lower():
                diagnostic.extend(lines[index:index+30])
        for line in list(dict.fromkeys(diagnostic))[:100]: print(line[:500],flush=True)
        records.append({'工程':name,'終了コード':p.returncode,'診断':list(dict.fromkeys(diagnostic))[:100]})
        return p
    abi_preparations=[];game_preparations=[];sdk_preparations=[]
    if abi:
        p=run([sys.executable,native/'tools/fetch_befix.py','--port-root',source/'abi-port'],'GX-固定変換器取得',120)
        if p.returncode: raise RuntimeError('GX ABI検証用の固定変換器を取得できませんでした')
    def build(label,ios):
        directory=source/('build-'+label); sdk='iphoneos' if ios else 'macosx'
        args=['cmake','-S',native/'renderer-check','-B',directory,'-G','Ninja' if shutil.which('ninja') else 'Unix Makefiles',
              '-DORRE_RENDERER_SOURCE='+str(source),'-DORRE_RENDERER_BRIDGE=ON','-DORRE_RENDERER_GPU='+('ON' if gpu else 'OFF'),'-DCMAKE_BUILD_TYPE=Release',
              '-DCMAKE_OSX_SYSROOT='+sdk,'-DCMAKE_OSX_ARCHITECTURES='+('arm64' if ios else platform.machine()),
              '-DCMAKE_OSX_DEPLOYMENT_TARGET='+('17.4' if ios else '15.0'),'-DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED=NO']
        if ios: args+=['-DCMAKE_SYSTEM_NAME=iOS']
        if abi:
            from prepare_gx_abi import prepare
            abi_directory=source/('abi-'+label)
            compiler=subprocess.check_output(['xcrun','--sdk',sdk,'--find','clang'],text=True).strip()
            abi_preparations.append(prepare(source,abi_directory,compiler,'arm64-apple-ios17.4.0' if ios else 'arm64-apple-macos15.0',source/'abi-port'))
            args+=['-DORRE_RENDERER_ABI=ON','-DORRE_GX_ABI_DIR='+str(abi_directory)]
            if game:
                from prepare_game_gx import prepare as prepare_game
                game_directory=source/('game-'+label)
                game_preparations.append(prepare_game(source,game_directory,compiler,'arm64-apple-ios17.4.0' if ios else 'arm64-apple-macos15.0',source/'abi-port'))
                args+=['-DORRE_GAME_GX=ON','-DORRE_GAME_GX_DIR='+str(game_directory)]
                if fifo:
                    from build_extra_probe import build_probe
                    fifo_directory=source/('fifo-'+label)
                    build_probe(compiler,source/'abi-port',fifo_directory,'arm64-apple-ios17.4.0' if ios else 'arm64-apple-macos15.0',native,
                                native/'probes/fifo_callback_probe.c','fifo_callback',False,'orre_fifo_callback_extra')
                    args+=['-DORRE_GAME_FIFO=ON','-DORRE_FIFO_PROBE_DIR='+str(fifo_directory)]
                    if sdk:
                        from prepare_fifo_sdk import prepare as prepare_sdk
                        sdk_directory=source/('fifo-sdk-'+label)
                        prepared_sdk=prepare_sdk(compiler,source/'abi-port',sdk_directory,'arm64-apple-ios17.4.0' if ios else 'arm64-apple-macos15.0',native)
                        prepared_sdk['変換コールバックSHA256']=hashlib.sha256((fifo_directory/'extra.o').read_bytes()).hexdigest()
                        sdk_preparations.append(prepared_sdk)
                        args+=['-DORRE_FIFO_SDK=ON','-DORRE_FIFO_SDK_DIR='+str(sdk_directory)]
        for lang,compiler in [('C','clang'),('CXX','clang++')]:
            args+=['-DCMAKE_'+lang+'_COMPILER='+subprocess.check_output(['xcrun','--sdk',sdk,'--find',compiler],text=True).strip()]
        p=run(args,label+'-構成',180)
        if p.returncode==0: p=run(['cmake','--build',directory,'--parallel','3'],label+'-ビルド')
        return directory,p.returncode
    ios,ios_code=build('iOS接続',True)
    mac,mac_code=(None,None) if ios_code else build('Macメモリー接続',False)
    tests=None; rejected=False; ios_verified=False; namespace_verified=False
    if ios_code==0:
        targets=json.loads((ios/'renderer-targets.json').read_text())
        executable=Path(targets['executable']); library=Path(targets['library'])
        if not executable.resolve().is_relative_to(ios) or not library.resolve().is_relative_to(ios): raise RuntimeError('生成物が検証領域外です')
        assert struct.unpack_from('<II',executable.read_bytes())==(0xfeedfacf,0x100000c)
        load=subprocess.check_output(['xcrun','vtool','-show-build',str(executable)],text=True)
        assert re.search(r'platform\s+IOS\b',load)
        symbols=subprocess.check_output(['xcrun','nm','-gU',str(library)],text=True)
        assert re.search(r'\bT _orre_sms_GXBegin\b',symbols)
        assert not re.search(r'\bT _GXBegin\b',symbols)
        namespace_verified=True; ios_verified=True
    if mac_code==0:
        executable=Path(json.loads((mac/'bridge-target.json').read_text())['executable'])
        if not executable.resolve().is_relative_to(mac): raise RuntimeError('検証プログラムが領域外です')
        p=run([executable],'動的メモリー実行',90)
        text=p.stdout.decode('utf-8',errors='replace'); match=re.search(r'動的メモリー接続：(\d+)項目成功',text)
        if p.returncode==0 and match: tests=int(match.group(1)); print(text,flush=True)
        p=run([executable,'--bad-pointer'],'領域外ポインター拒否',30)
        rejected=p.returncode==-signal.SIGABRT and b'32bit' in p.stdout
    gpu_code=None; gpu_tests=None; device=None; previews={}
    if gpu and mac_code==0:
        executable=Path(json.loads((mac/'gpu-target.json').read_text())['executable'])
        if not executable.resolve().is_relative_to(mac): raise RuntimeError('GPU検証プログラムが領域外です')
        pixels=source/'private-gpu-pixels'; pixels.mkdir(exist_ok=True)
        p=run([executable,pixels],'既存Metal GPU描画実行',120); gpu_code=p.returncode
        text=p.stdout.decode('utf-8',errors='replace'); print(text,flush=True)
        match=re.search(r'既存Metal GPU描画：(\d+)項目成功',text)
        device_match=re.search(r'Metalデバイス：([^\n]+)',text)
        device=device_match.group(1) if device_match else None
        if gpu_code==0 and match:
            gpu_tests=int(match.group(1))
            from renderer_pixels import write_png
            for name in ('gpu-triangle','gpu-texture'):
                target=output/(name+'.png'); write_png(pixels/(name+'.rgba'),target)
                previews[target.name]=hashlib.sha256(target.read_bytes()).hexdigest()
    abi_success=False; abi_tests=None; abi_rejections={}
    if abi and mac_code==0:
        executable=Path(json.loads((mac/'gx-abi-target.json').read_text())['executable'])
        if not executable.resolve().is_relative_to(mac): raise RuntimeError('GX ABI実行ファイルが領域外です')
        p=run([executable],'変換コードと既存GX行列',90)
        text=p.stdout.decode('utf-8',errors='replace');print(text,flush=True)
        match=re.search(r'変換コードと既存GX行列：(\d+)項目成功',text)
        if p.returncode==0 and match:abi_tests=int(match.group(1))
        for case in ('range','align','type','output','stale','thread'):
            p=run([executable,case],'GX-拒否-'+case,30)
            abi_rejections[case]=p.returncode==-signal.SIGABRT and 'GX ABI境界'.encode('utf-8') in p.stdout
        abi_success=abi_tests is not None and all(abi_rejections.values())
        abi_report={'段階':'工程20。変換コードと既存GX行列ラッパーの型・バイト順・実XF状態',
                    '成功':abi_success,'実行検査数':abi_tests,'拒否条件':abi_rejections,'固定取得と生成':abi_preparations,
                    'iOS': 'arm64/iPhone SDKの厳格リンクを確認。新規ABI試験のiPhone実行は未確認',
                    '範囲':'自作32bit Cをbefixで静的変換し、独自スタックから上流行列ラッパーを呼ぶ。位置/法線/2x4と3x4テクスチャー/投影/出力floatを実XF状態とBEメモリーで照合',
                    '未対応':'全ゲーム関数登録表は未切替。原作GX/FIFO・TEV・頂点/テクスチャーのゲーム描画、タイトル起動は未完成',
                    '公開':'独自診断だけ。元の行列ラッパーと抽出ソース/生成バイナリーは公開成果物へ含めない'}
        (output/'gx-abi-report.json').write_text(json.dumps(abi_report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    game_success=False;game_tests=None;game_images={}
    if game and mac_code==0:
        executable=Path(json.loads((mac/'game-gx-target.json').read_text())['executable'])
        if not executable.resolve().is_relative_to(mac):raise RuntimeError('原作GX検証の実行ファイルが領域外です')
        pixels=source/'private-game-gx-pixels';pixels.mkdir(exist_ok=True)
        p=run([executable,pixels],'原作初期化とGX描画',180)
        text=p.stdout.decode('utf-8',errors='replace');print(text,flush=True)
        print('原作初期化/GXの終了コード：'+str(p.returncode),flush=True)
        if p.returncode in (-signal.SIGSEGV,-signal.SIGABRT):
            debug=run(['xcrun','lldb','--batch','-o','run','-o','thread backtrace all','--',executable,pixels],'原作GX停止位置の診断',120)
            print('\n'.join(debug.stdout.decode('utf-8',errors='replace').splitlines()[-100:]),flush=True)
        match=re.search(r'原作初期化とGX描画：(\d+)項目成功',text)
        if p.returncode==0 and match:
            game_tests=int(match.group(1));game_success=True
            from renderer_pixels import write_png
            for name in ('game-gx-triangle','game-gx-shifted'):
                target=output/(name+'.png');write_png(pixels/(name+'.rgba'),target);game_images[target.name]=hashlib.sha256(target.read_bytes()).hexdigest()
        game_report={'段階':'工程21。原作GSmtx初期化からGX/FIFO/TEVとMetal実画素へ接続','成功':game_success,'実行検査数':game_tests,
                     '実行終了コード':p.returncode,'固定生成':game_preparations,'自作合成画像SHA256':game_images,
                     '原作関数':'固定版GSmtx.cppの初期化を静的変換。データを独自追加領域に再配置し、原作SDKの実際のPSMTXIdentityへ接続',
                     '描画':'自作頂点を変換CのMMIO書込からGX/FIFO/TEV/Metalへ渡す。行列を8px変更した結果、EFB実画素・XFBコピー・クリアと終了/再初期化を照合',
                     'iPhone':'iPhone SDKのコンパイル/厳格リンクまで。新規試験のiPhone実行は未確認',
                     '未完成':'原作ゲーム全体の関数登録表/FIFO切替、実際のゲーム頂点/アセット、タイトル起動、音声・操作・保存・日本語パック統合',
                     '公開':'自作ツール・独自診断・自作合成画像だけ。原作ソース/抽出関数/生成バイナリー・ROMは公開成果物へ含めない'}
        (output/'game-gx-report.json').write_text(json.dumps(game_report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    fifo_success=False;fifo_tests=None;fifo_images={};sdk_tests=None;sdk_rejections={};event_tests=None;recovery=False
    if fifo and mac_code==0:
        executable=Path(json.loads((mac/'fifo-target.json').read_text())['executable'])
        if not executable.resolve().is_relative_to(mac):raise RuntimeError('FIFO実行ファイルが領域外です')
        pixels=source/'private-fifo-pixels';pixels.mkdir(exist_ok=True)
        p=run([executable,pixels],'XD FIFO記録とGP実行',180)
        text=p.stdout.decode('utf-8',errors='replace');print(text,flush=True);print('XD FIFO終了コード：'+str(p.returncode),flush=True)
        recovery='FIFO失敗後再初期化：成功' in text
        match=re.search(r'XD FIFO：(\d+)項目成功',text)
        if p.returncode==0 and match:
            fifo_tests=int(match.group(1));fifo_success=True
            if sdk:
                sdk_match=re.search(r'FIFO SDK：(\d+)項目成功',text)
                if sdk_match:sdk_tests=int(sdk_match.group(1))
                event_match=re.search(r'FIFO通知/保存：(\d+)項目成功',text)
                if event_match:event_tests=int(event_match.group(1))
            from renderer_pixels import write_png
            for name in ('fifo-recorded','fifo-wrapped'):
                target=output/(name+'.png');write_png(pixels/(name+'.rgba'),target);fifo_images[target.name]=hashlib.sha256(target.read_bytes()).hexdigest()
        if sdk and fifo_success:
            for case in ('range','align','descriptor','watermark','stale','thread','callback','callback-args','snapshot','alias'):
                negative=run([executable,pixels,case],'FIFO-SDK-拒否-'+case,90)
                sdk_rejections[case]=negative.returncode==-signal.SIGABRT and 'FIFO SDK境界'.encode('utf-8') in negative.stdout
            fifo_success=fifo_success and sdk_tests is not None and event_tests is not None and recovery and all(sdk_rejections.values())
        (output/'fifo-report.json').write_text(json.dumps({'段階':'工程25。SDK通知・FIFO保存/復元' if sdk else '工程23。XDの分離CPU/GP FIFO','成功':fifo_success,'実行検査数':fifo_tests,'終了コード':p.returncode,
          '内容':'BE記述子、変換CのAPI/MMIO記録、32バイト整列、GP実行、リング折り返し、実画素、PI書込位置、遅延通知、独自スタック上の変換Cコールバック、取消・未完/上書き拒否・再初期化',
          '自作合成画像SHA256':fifo_images,'コールバック入力SHA256':hashlib.sha256((native/'probes/fifo_callback_probe.c').read_bytes()).hexdigest(),
          'FIFO SDK検査数':sdk_tests,'FIFO SDK拒否条件':sdk_rejections,'FIFO SDK生成':sdk_preparations,'FIFO通知保存検査数':event_tests,
          '失敗後の所有資源解放と再初期化':recovery,
          '未完成':'FIFO基盤の単独検証。全ゲームのSDK呼出し/関数登録表、MMIO読取、ゲームアセット、タイトル起動は未接続。iPhone実行も未確認',
          '公開':'独自診断と合成画像だけ。原作ソース・生成物・IPAは公開しない'},ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    base_success=ios_verified and namespace_verified and tests is not None and rejected
    success=base_success and (not gpu or gpu_tests is not None) and (not abi or abi_success) and (not game or game_success) and (not fifo or fifo_success)
    report={'段階':'工程17。既存Metal描画部の合成三角形/テクスチャー・実画素・終了と再初期化' if gpu else '工程16。既存Metal描画部のUIKit入口・動的メモリー接続・限定GXとの名前分離',
            '固定コミット':pins['固定コミット'],'固定ソースファイル数':len(pins['ファイル']),'適応':patches,
            'iPhoneビルド終了コード':ios_code,'Macビルド終了コード':mac_code,'Mac CPU':platform.machine(),
            'iOS実機arm64形式':ios_verified,'名前分離確認':namespace_verified,'実行したメモリー検査数':tests,
            '領域外ポインター拒否':rejected,'工程結果':records,'基盤検証成功':base_success,'成功':success,
            'GPU実行終了コード':gpu_code,'GPUデバイス':device,'GPU実行検査数':gpu_tests,'合成画像SHA256':previews,
            'GX行列ABI検証数':abi_tests,'GX行列ABI拒否検証':abi_rejections,
            '原作初期化GX検証数':game_tests,'原作初期化GX合成画像SHA256':game_images,
            'XD FIFO検証数':fifo_tests,'XD FIFO合成画像SHA256':fifo_images,
            'GPUなしの扱い':'終了77の場合は未実施。画素検証の成功には数えない',
            'UIKit入口':'別のCAMetalLayerを渡す。メインスレッドのCADisplayLinkから同じ自作三角形とpresentを実行する構成。元の検証用MTKViewと共有しない',
            '寿命':'描画中は既存guest_windowのruntime_usersを保持し、終了後に解放。取得/解放は同じスレッド',
            '未検証':'UIKit入口とMetalのiPhone GPU実行。原作GX/FIFO/TEVとの結合、全ゲーム起動、音声・操作・保存',
            '公開':'自作ツールと独自診断だけ。上流包括許諾は未確認。元ソース/生成バイナリー・ROM・SDK・署名情報を配布しない'}
    (output/'metal-renderer-report.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    text='既存Metal描画部の接続/描画検証\n成功：'+str(success)+'\niPhoneビルド：'+str(ios_code)+'\nMacメモリー実行検査数：'+str(tests)+'\n領域外ポインター拒否：'+str(rejected)+'\nGPU実行終了コード：'+str(gpu_code)+'\nGPU画素等検査数：'+str(gpu_tests)+'\niPhone実機GPU実行とゲーム起動は未検証。元ソース/生成バイナリーは配布しません。\n'
    (output/'検証結果_日本語.txt').write_text(text,encoding='utf-8'); print(text,flush=True)
    return success or (base_success and gpu_code==77 and (not abi or abi_success) and not game and not fifo)

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__); parser.add_argument('--source',required=True); parser.add_argument('--output',required=True)
    parser.add_argument('--gpu',action='store_true')
    parser.add_argument('--abi',action='store_true')
    parser.add_argument('--game-gx',action='store_true')
    parser.add_argument('--fifo',action='store_true')
    parser.add_argument('--fifo-sdk',action='store_true')
    args=parser.parse_args(); sys.exit(0 if check(args.source,args.output,args.gpu,args.abi,args.game_gx,args.fifo,args.fifo_sdk) else 1)

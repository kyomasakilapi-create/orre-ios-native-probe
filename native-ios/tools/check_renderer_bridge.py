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

def check(source,output):
    if sys.platform!='darwin': raise RuntimeError('MacとApple SDKで実行してください')
    native=Path(__file__).resolve().parents[1]
    source=Path(source).resolve(); output=Path(output).resolve(); output.mkdir(parents=True,exist_ok=True)
    logs=output/'private-logs'; logs.mkdir(exist_ok=True)
    pins=fetch(source); patches=adapt(source,pins,bridge=True); records=[]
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
    def build(label,ios):
        directory=source/('build-'+label); sdk='iphoneos' if ios else 'macosx'
        args=['cmake','-S',native/'renderer-check','-B',directory,'-G','Ninja' if shutil.which('ninja') else 'Unix Makefiles',
              '-DORRE_RENDERER_SOURCE='+str(source),'-DORRE_RENDERER_BRIDGE=ON','-DCMAKE_BUILD_TYPE=Release',
              '-DCMAKE_OSX_SYSROOT='+sdk,'-DCMAKE_OSX_ARCHITECTURES='+('arm64' if ios else platform.machine()),
              '-DCMAKE_OSX_DEPLOYMENT_TARGET='+('17.4' if ios else '15.0'),'-DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED=NO']
        if ios: args+=['-DCMAKE_SYSTEM_NAME=iOS']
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
    success=ios_verified and namespace_verified and tests is not None and rejected
    report={'段階':'工程16。既存Metal描画部のUIKit入口・動的メモリー接続・限定GXとの名前分離',
            '固定コミット':pins['固定コミット'],'固定ソースファイル数':len(pins['ファイル']),'適応':patches,
            'iPhoneビルド終了コード':ios_code,'Macビルド終了コード':mac_code,'Mac CPU':platform.machine(),
            'iOS実機arm64形式':ios_verified,'名前分離確認':namespace_verified,'実行したメモリー検査数':tests,
            '領域外ポインター拒否':rejected,'工程結果':records,'成功':success,
            'UIKit入口':'別のCAMetalLayerを渡す。メインスレッドのCADisplayLinkから合成クリアとpresentを実行する構成。元の検証用MTKViewと共有しない',
            '寿命':'描画中は既存guest_windowのruntime_usersを保持し、終了後に解放。取得/解放は同じスレッド',
            '未検証':'UIKit入口とMetalのiPhone GPU実行。合成三角形/テクスチャーと原作GXの結合、全ゲーム起動、音声・操作・保存',
            '公開':'自作ツールと独自診断だけ。上流包括許諾は未確認。元ソース/生成バイナリー・ROM・SDK・署名情報を配布しない'}
    (output/'metal-renderer-report.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    text='工程16：既存Metal描画部の接続検証\n成功：'+str(success)+'\niPhoneビルド：'+str(ios_code)+'\nMac実行検査数：'+str(tests)+'\n領域外ポインター拒否：'+str(rejected)+'\n実機GPU実行とゲーム起動は未検証。元ソース/生成バイナリーは配布しません。\n'
    (output/'検証結果_日本語.txt').write_text(text,encoding='utf-8'); print(text,flush=True)
    return success

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__); parser.add_argument('--source',required=True); parser.add_argument('--output',required=True)
    args=parser.parse_args(); sys.exit(0 if check(args.source,args.output) else 1)

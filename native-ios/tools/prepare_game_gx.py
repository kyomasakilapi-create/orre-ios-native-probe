"""固定版の原作GSmtx初期化と自作頂点入力を同じ追加データ領域へ静的変換する。"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import urllib.request
from extra_data import ExtraPool,replace_symbols
from rewrite_ios_ir import rewrite

def prepare(source,output,clang,target,port,local_game=None,local_port=None):
    native=Path(__file__).resolve().parents[1];source=Path(source);output=Path(output);output.mkdir(parents=True,exist_ok=True)
    pins=json.loads(Path(__file__).with_name('game-matrix-pins.json').read_text(encoding='utf-8'))
    def fetch_group(info,folder,local,github):
        def one(row):
            name,value=row;path=folder/name
            if local:data=(Path(local)/name).read_bytes().replace(b'\r\n',b'\n')
            elif path.exists():data=path.read_bytes()
            else:
                url=('https://raw.githubusercontent.com/chasem-dev/Pokemon-XD-Decomp/'+info['固定コミット']+'/' if github else info['リポジトリ']+'/-/raw/'+info['固定コミット']+'/')+name
                with urllib.request.urlopen(urllib.request.Request(url,headers={'User-Agent':'OrreNativeProbe/GameGX'}),timeout=45) as response:data=response.read(value['バイト数']+1)
            if len(data)!=value['バイト数'] or hashlib.sha256(data).hexdigest()!=value['SHA256']:raise ValueError('原作行列ソースの固定ハッシュが不一致: '+name)
            path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(data)
        with ThreadPoolExecutor(max_workers=4) as pool:list(pool.map(one,info['ファイル'].items()))
    game=source/'original-game-matrix';host=source/'original-matrix-host'
    fetch_group(pins,game,local_game,True);fetch_group(pins['移植側'],host,local_port,False)
    def run(args):
        p=subprocess.run(list(map(str,args)),capture_output=True,timeout=120)
        if p.returncode:raise RuntimeError(p.stdout.decode('utf-8',errors='replace')+p.stderr.decode('utf-8',errors='replace'))
    syms=output/'symbols.json';syms.write_text(json.dumps({'data':{},'funcs':{},'locals':{}}),encoding='utf-8')
    pool=ExtraPool();modules=[]
    for unit,path,flags in [('original_gsmtx',game/pins['ソース'],['-x','c++','-std=gnu++11','-D__MWERKS__=0x2407','-fms-extensions',
             '-include',host/'port_include/colo_compat.h','-include',host/'port_include/xd_compat.h','-I'+str(game/'include'),'-I'+str(game/'include/libc')]),
             ('game_gx_probe',native/'probes/game_gx_probe.c',[])]:
        raw=output/(unit+'.raw.ll');arm=output/(unit+'.arm.ll')
        run([clang,'--no-default-config','--target=x86_64-linux-gnux32','-ffreestanding','-fno-builtin','-fno-pic','-fwrapv','-fno-strict-aliasing',
             '-fno-delete-null-pointer-checks','-ffp-contract=off','-ftrivial-auto-var-init=zero','-O0','-Xclang','-disable-O0-optnone',*flags,'-S','-emit-llvm',path,'-o',raw])
        run([sys.executable,'-X','utf8','-I',Path(port)/'tools/befix.py',raw,arm,'--unit',unit,'--syms',syms,'--arm64'])
        pool.collect(unit,arm.read_text(encoding='utf-8'),{});modules.append(unit)
    pool.finalize();aliases={name:'orre_sms_'+name for name in ('GXClearVtxDesc','GXSetVtxDesc','GXSetVtxAttrFmt','GXBegin')}
    aliases.update({name:'orre_game_'+name for name in ('colo_wgpipe_i8','colo_wgpipe_i16','colo_wgpipe_i32','colo_wgpipe_i64')})
    for unit in modules:
        text,addresses,functions=pool.prepare(unit)
        text=rewrite(text,addresses,allow_dispatch=True,allow_extra=True,function_aliases=functions)
        path=output/(unit+'.ios.ll');path.write_text(replace_symbols(text,aliases),encoding='utf-8',newline='\n')
        run([clang,'--no-default-config','--target='+target,'-ffp-contract=off','-fno-stack-protector','-O2','-Wno-override-module','-c',path,'-o',output/(unit+'.o')])
    identity=pool.entries['','mtxIdent'].address
    registry=pool.registry_c().replace('orre_compiled_extra','orre_game_gx_extra').replace('orre_extra_functions','orre_game_gx_functions').replace('orre_extra_ctors','orre_game_gx_ctors')
    registry+='\nconst uint32_t orre_game_identity_address=UINT32_C('+str(identity)+');\n'
    (output/'game_registry.c').write_text(registry,encoding='utf-8',newline='\n')
    if len(pool.constructors)!=1:raise ValueError('原作の初期化関数を1件登録できませんでした')
    # 原作移植のPSMTXIdentityと、BE書込のstmをそのまま抽出。名前だけを分離する。
    text=(host/'host/mtx.c').read_text(encoding='utf-8');pieces=[]
    for name in ('stm','PSMTXIdentity'):
        matches=list(re.finditer(r'(?m)^(?:static )?void '+name+r'\(',text));assert len(matches)==1
        start=matches[0].start();end=text.index('{',start)+1;depth=1
        while depth:
            depth+=(text[end]=='{')-(text[end]=='}');end+=1
        pieces.append(text[start:end])
    extracted='\n'.join(pieces).replace('void PSMTXIdentity(','void orre_upstream_PSMTXIdentity(')
    (output/'matrix_host.cpp').write_text('#include "gx_abi_compat.h"\ntypedef f32 M34[3][4];\nextern "C" {\n'+extracted+'\n}\n',encoding='utf-8',newline='\n')
    report={'原作固定コミット':pins['固定コミット'],'原作ソース':pins['ソース'],'原作ファイル数':len(pins['ファイル']),
            '原作ソースSHA256':pins['ファイル'][pins['ソース']]['SHA256'],'原作初期化関数数':len(pool.constructors),'追加データバイト数':len(pool.blob),
            '行列配置アドレス':identity,'対象':target,'生成オブジェクトSHA256':{unit:hashlib.sha256((output/(unit+'.o')).read_bytes()).hexdigest() for unit in modules},
            '生成ファイルSHA256':{name:hashlib.sha256((output/name).read_bytes()).hexdigest() for name in ('original_gsmtx.o','game_gx_probe.o','game_registry.c','matrix_host.cpp')},
            '範囲':'原作GSmtx初期化を静的変換。行列は独自追加領域へ再配置する。合成頂点は自作で、原作ゲーム全体の実行や描画ではない'}
    (output/'game-prepare-report.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    return report

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('source','output','clang','target','port'):p.add_argument('--'+name,required=True)
    p.add_argument('--local-game');p.add_argument('--local-port');a=p.parse_args();prepare(a.source,a.output,a.clang,a.target,a.port,a.local_game,a.local_port)

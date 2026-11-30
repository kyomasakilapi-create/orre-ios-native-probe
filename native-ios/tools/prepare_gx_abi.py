"""固定上流の行列ラッパーをCIの一時領域だけへ抽出し、自作呼出しを静的変換する。"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import urllib.request
from build_extra_probe import build_probe

def prepare(source,output,clang,target,port,local=None):
    source=Path(source);output=Path(output);output.mkdir(parents=True,exist_ok=True)
    native=Path(__file__).resolve().parents[1]
    pins=json.loads(Path(__file__).with_name('gx-abi-pins.json').read_text(encoding='utf-8'))
    path=source/pins['ファイル']
    if local: data=(Path(local)/pins['ファイル']).read_bytes().replace(b'\r\n',b'\n')
    elif path.exists():data=path.read_bytes()
    else:
        url=pins['リポジトリ']+'/-/raw/'+pins['固定コミット']+'/'+pins['ファイル']
        with urllib.request.urlopen(urllib.request.Request(url,headers={'User-Agent':'OrreNativeProbe/GXABI'}),timeout=45) as response:data=response.read(pins['バイト数']+1)
    if len(data)!=pins['バイト数'] or hashlib.sha256(data).hexdigest()!=pins['SHA256']:raise ValueError('GX行列ラッパーの固定SHA256/サイズが不一致')
    path.parent.mkdir(parents=True,exist_ok=True);path.write_bytes(data)
    text=data.decode('utf-8');pieces=[];hashes={}
    for name in pins['抽出関数']:
        matches=list(re.finditer(r'(?m)^(?:static )?void '+re.escape(name)+r'\(',text))
        if len(matches)!=1:raise ValueError('固定関数の抽出位置が不一致: '+name)
        start=matches[0].start();brace=text.index('{',start);depth=1;end=brace+1
        # この固定ファイルの対象関数には文字列/コメント内の波括弧がない。
        while depth:
            if text[end]=='{':depth+=1
            if text[end]=='}':depth-=1
            end+=1
        piece=text[start:end];pieces.append(piece);hashes[name]=hashlib.sha256(piece.encode('utf-8')).hexdigest()
    (output/'gx_wrappers.cpp').write_text('#include "gx_abi_compat.h"\nextern "C" {\n'+'\n'.join(pieces)+'\n}\n',encoding='utf-8',newline='\n')
    obj,registry,pool=build_probe(clang,port,output,target,native,native/'probes/gx_abi_probe.c','gx_abi_probe',False,'orre_gx_abi_extra')
    report={'上流ファイル':pins['ファイル'],'固定コミット':pins['固定コミット'],'SHA256':pins['SHA256'],
            '抽出関数SHA256':hashes,'対象':target,'自作変換コードSHA256':hashlib.sha256(obj.read_bytes()).hexdigest(),
            '行列ラッパー生成SHA256':hashlib.sha256((output/'gx_wrappers.cpp').read_bytes()).hexdigest(),
            '自作追加データバイト数':len(pool.blob),'原作ゲーム関数':'原作全体/関数登録表は切替しない。今回は自作32bit Cから実際の上流GX行列ラッパーを呼ぶ'}
    (output/'prepare-report.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
    return report

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    for name in ('source','output','clang','target','port'):p.add_argument('--'+name,required=True)
    p.add_argument('--local');a=p.parse_args();prepare(a.source,a.output,a.clang,a.target,a.port,a.local)

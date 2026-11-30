"""固定版の既存Metal描画部をハッシュ照合して取得する。取得先は公開コードの外に置く。"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path,PurePosixPath
import time
import urllib.request

def fetch(output,local_root=None,local_archives=None):
    output=Path(output); pins=json.loads(Path(__file__).with_name('metal-renderer-pins.json').read_text(encoding='utf-8'))
    def download(url,limit):
        for attempt in range(3):
            try:
                request=urllib.request.Request(url,headers={'User-Agent':'OrreNativeProbe/MetalCheck'})
                with urllib.request.urlopen(request,timeout=45) as response: data=response.read(limit+1)
                if len(data)>limit: raise ValueError('取得ファイルが上限を超えています')
                return data
            except Exception:
                if attempt==2: raise
                time.sleep(attempt+1)
    def one(item):
        name,row=item; relative=PurePosixPath(name)
        if relative.is_absolute() or '..' in relative.parts or not (name=='host/bundle.c' or name.startswith(('ext/sms_gx/','ext/port_headers/','ext/dolphin_sdk/'))): raise ValueError('取得先が不正です')
        target=output/name
        if local_root: data=(Path(local_root)/name).read_bytes().replace(b'\r\n',b'\n')
        elif target.exists(): data=target.read_bytes()
        else: data=download(pins['リポジトリ']+'/-/raw/'+pins['固定コミット']+'/'+name,row['バイト数'])
        if len(data)!=row['バイト数'] or hashlib.sha256(data).hexdigest()!=row['SHA256']: raise ValueError('固定ソースのサイズ/SHA256が不一致: '+name)
        target.parent.mkdir(parents=True,exist_ok=True); target.write_bytes(data)
    with ThreadPoolExecutor(max_workers=6) as pool: list(pool.map(one,pins['ファイル'].items()))
    archives=output/'archives'; archives.mkdir(parents=True,exist_ok=True)
    for row in pins['依存アーカイブ']:
        target=archives/row['名前']
        if local_archives: data=(Path(local_archives)/row['名前']).read_bytes()
        elif target.exists(): data=target.read_bytes()
        else: data=download(row['URL'],16*1024*1024)
        if hashlib.sha256(data).hexdigest()!=row['SHA256']: raise ValueError('依存アーカイブのSHA256が不一致: '+row['名前'])
        target.write_bytes(data)
    print('固定Metal描画部'+str(len(pins['ファイル']))+'ファイルと2依存のSHA256一致を確認しました。',flush=True)
    return pins

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--output',required=True); p.add_argument('--local-root'); p.add_argument('--local-archives')
    a=p.parse_args(); fetch(a.output,a.local_root,a.local_archives)

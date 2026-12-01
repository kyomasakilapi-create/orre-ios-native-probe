"""本人専用IPAを固定の非公開Gitリポジトリへ配置する。秘密鍵設定の承認後だけ使用する。"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import plistlib
import shlex
import shutil
import subprocess
import tempfile
import zipfile

TARGET='git@github.com:kyomasakilapi-create/orre-ios-device-builds.git'

def publish(ipa,report):
    key=os.environ.get('ORRE_DEVICE_DEPLOY_KEY','')
    if not key: raise RuntimeError('承認済みの本人専用配置鍵が未設定です。配置は実行しません')
    ipa=Path(ipa).resolve(); report=Path(report).resolve(); value=json.loads(report.read_text(encoding='utf-8'))
    version=value['版']
    if not value['成功'] or version not in ('0.12.0','0.13.0','0.14.0','0.15.0','0.16.0','0.17.0') or value['バンドルID']!='dev.orre.nativeprobe': raise RuntimeError('検証済みアプリではありません')
    if version=='0.14.0' and (value.get('FIFO検査数')!=246 or not value.get('FIFO SDK検査数') or value.get('同梱ファイル数')!=16):raise RuntimeError('FIFOの確認記録がありません')
    if version=='0.15.0' and (value.get('FIFO検査数')!=246 or not value.get('FIFO通知保存検査数') or value.get('FIFO SDK数')!=19 or value.get('同梱ファイル数')!=16):raise RuntimeError('SDK通知保存の確認記録がありません')
    fifo_counts={'0.16.0':(364,274,128,20,16),'0.17.0':(374,274,128,21,16)}
    if version in fifo_counts:
        counts=tuple(value.get(name) for name in ('FIFO検査数','FIFO SDK検査数','FIFO通知保存検査数','FIFO SDK数','同梱ファイル数'))
        if counts!=fifo_counts[version]:raise RuntimeError('GXとFIFO接続の確認記録がありません')
    if ipa.stat().st_size!=value['IPAバイト数'] or hashlib.sha256(ipa.read_bytes()).hexdigest()!=value['IPA SHA256']: raise RuntimeError('検証後にIPAが変わりました')
    if ipa.stat().st_size>90*1024*1024: raise RuntimeError('本人専用配置のサイズ上限を超えています')
    with zipfile.ZipFile(ipa) as archive:
        if archive.testzip() is not None: raise RuntimeError('IPAのCRCが不一致です')
        info=plistlib.loads(archive.read('Payload/OrreNativeProbe.app/Info.plist'))
        if info['CFBundleShortVersionString']!=version or info['CFBundleIdentifier']!='dev.orre.nativeprobe': raise RuntimeError('IPAの版とIDが不一致です')
    hosts=Path(__file__).resolve().parents[1]/'ci/delivery-known-hosts.txt'
    if not hosts.exists() or not all(line.startswith('github.com ssh-') or line.startswith('github.com ecdsa-') for line in hosts.read_text().splitlines()): raise RuntimeError('GitHub公開ホスト鍵が不正です')
    with tempfile.TemporaryDirectory(prefix='orre-device-delivery-') as temporary:
        directory=Path(temporary); private_key=directory/'key'; private_key.write_text(key.rstrip()+'\n',encoding='utf-8'); private_key.chmod(0o600)
        env=os.environ.copy(); env.pop('ORRE_DEVICE_DEPLOY_KEY',None)
        env['GIT_SSH_COMMAND']='ssh -i '+shlex.quote(str(private_key))+' -o IdentitiesOnly=yes -o StrictHostKeyChecking=yes -o UserKnownHostsFile='+shlex.quote(str(hosts))
        checkout=directory/'destination'
        def run(args):
            result=subprocess.run(['git',*map(str,args)],env=env,stdout=subprocess.PIPE,stderr=subprocess.PIPE,timeout=120)
            if result.returncode: raise RuntimeError('本人専用Git配置に失敗しました。秘密鍵や生成物はログへ出力しません')
        run(['clone','--depth=1',TARGET,checkout])
        builds=checkout/'builds'; builds.mkdir(exist_ok=True)
        destination=builds/ipa.name
        if destination.exists():
            if hashlib.sha256(destination.read_bytes()).hexdigest()!=value['IPA SHA256']:
                raise RuntimeError('同じ版の配置済みIPAと内容が異なります')
            print('同じ内容のIPAを本人専用リポジトリで確認しました。',flush=True)
            return
        shutil.copyfile(ipa,destination)
        value['配置済みファイル']=ipa.name; value['ソースコミット']=os.environ.get('GITHUB_SHA','')
        (builds/'検証記録_日本語.json').write_text(json.dumps(value,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
        (builds/('検証記録_'+version+'_日本語.json')).write_text(json.dumps(value,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
        button='FIFOとSDK接続を検証' if version in ('0.14.0','0.15.0',*fifo_counts) else '原作初期化とGX描画を検証' if version=='0.13.0' else '既存Metalで描画を検証'
        (checkout/'README.md').write_text('# 本人専用Orre検証アプリ\n\n['+version+'のIPA](builds/'+ipa.name+')をダウンロードし、SideStoreの＋から既存Orre Native Probeへ上書きしてください。アプリは削除しません。\n\n「'+button+'」を押します。頂点は自作の試験用データです。原作ゲーム全体の起動は未完成です。ROM・Apple認証情報・署名情報は含みません。\n',encoding='utf-8')
        run(['-C',checkout,'config','user.name','Orre Build'])
        run(['-C',checkout,'config','user.email','orre-build@users.noreply.github.com'])
        run(['-C',checkout,'add','--','README.md','builds'])
        changed=subprocess.run(['git','-C',str(checkout),'diff','--cached','--quiet'],env=env).returncode
        if changed:
            run(['-C',checkout,'commit','-m','本人専用'+version+'の検証済みIPAを配置'])
            run(['-C',checkout,'push','origin','HEAD:main'])
    print('本人専用の非公開リポジトリへ検証済みIPAを配置しました。',flush=True)

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__); parser.add_argument('--ipa',required=True); parser.add_argument('--report',required=True)
    args=parser.parse_args(); publish(args.ipa,args.report)

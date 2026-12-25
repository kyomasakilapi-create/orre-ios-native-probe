"""本人専用IPAを固定の非公開Gitリポジトリへ配置する。秘密鍵設定の承認後だけ使用する。"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import plistlib
import re
import shlex
import shutil
import subprocess
import tempfile
import zipfile

TARGET='git@github.com:kyomasakilapi-create/orre-ios-device-builds.git'

def validate_retail(ipa, value):
    from build_ios_retail import BUILD, BUNDLE_FILES, BUNDLE_ID, IPA_NAME, VERSION, inspect_ipa
    from colosseum_ipa_registry import REQUIRED_ENTRIES
    dual = value.get('二作品の厳格リンク', {})
    check_registry = int(BUILD) >= 61
    checked_count = dual.get('GC6E01登録DOL関数') if check_registry else None
    source = os.environ.get('GITHUB_SHA', '')
    if (not re.fullmatch(r'[0-9a-f]{40}', source) or value['ソースコミット'] != source
            or (value['版'], value['ビルド番号'], value['バンドルID']) != (VERSION, BUILD, BUNDLE_ID)
            or (int(BUILD) >= 57 and not (
                dual.get('GC6E01生成単位') == 1633
                and dual.get('共有Metalアーカイブ') == 1
                and dual.get('未解決') == dual.get('重複') == 0))
            or value['成功'] is not True or value['原作ROMの入力'] is not False
            or value['実機向け厳格リンク未解決数'] != 0 or value['原作の静的生成単位数'] != 552
            or not value['Mac無ディスク試験']['Metal初期化']
            or not value['Mac無ディスク試験']['固定版の起動メモリー配置']
            or not value['Mac無ディスク試験']['描画の例外ベクターコピー']
            or not value['Mac無ディスク試験']['XFB用FIFOの原作接続']
            or not value['Mac無ディスク試験']['描画計測の同期通知']
            or not value['Mac無ディスク試験']['材質クラスの継承初期化']
            or not value['Mac無ディスク試験']['描画FIFOの連続転送']
            or not value['Mac無ディスク試験']['描画レイヤーのFIFO解放と再利用']
            or not value['Mac無ディスク試験']['補助スレッドの再走査とXFBコピー']
            or not value['Mac無ディスク試験']['映像出力とMetal画素の受け渡し']
            or not value['Mac無ディスク試験']['警告画面の時間切れ']
            or not value['Mac無ディスク試験']['ロゴのフェード進行']
            or not value['Mac無ディスク試験']['合成PCMの音声DMA']
            or not value['Mac無ディスク試験']['FIFO診断の安全な継続と停止']
            or not value['Mac無ディスク試験']['EFB・XFB・VIの画素診断']
            or not value['Mac無ディスク試験']['TEV設定とテクスチャ変換の診断']
            or not value['Mac無ディスク試験']['警告画面のA入力']
            or not value['Mac無ディスク試験']['原作形式のテクスチャ記述子と描画']
            or not value['Mac起動ログ試験'].startswith('PASS: startup log ')
            or not value['Mac合成ディスク試験']['原作のディスク選択'].startswith('PASS: retail disc opening ')
            or not value['Mac合成ディスク試験']['ディスク取り込み'].startswith('PASS: disc import ')
            or not value['Mac合成ディスク試験']['DVD制御と非同期読み込み'].startswith('時刻・アリーナ・割り込み・DVD同期/非同期通知')
            or value['同梱ファイル'] != sorted(BUNDLE_FILES)
            or ipa.name != IPA_NAME
            or (check_registry and (checked_count is None
                or dual.get('IPA内のGC6E01起動関数照合') != len(REQUIRED_ENTRIES)
                or dual.get('IPA内のGC6E01起動関数不足') != 0))
            or inspect_ipa(ipa, colosseum_dol_entries=checked_count) != value['実行ファイルSHA256']):
        raise RuntimeError('iPhone向け原作起動候補の検証記録が一致しません')
    return Path('builds/expanded-retail') / f"{VERSION}-b{BUILD}-{source[:12]}-{value['IPA SHA256'][:12]}"


def publish(ipa,report,expanded_retail=False):
    key=os.environ.get('ORRE_DEVICE_DEPLOY_KEY','')
    if not key: raise RuntimeError('承認済みの本人専用配置鍵が未設定です。配置は実行しません')
    ipa=Path(ipa).resolve(); report=Path(report).resolve(); value=json.loads(report.read_text(encoding='utf-8'))
    version=value['版']
    if ipa.stat().st_size > 90 * 1024 * 1024:
        raise RuntimeError('本人専用配置のサイズ上限を超えています')
    if ipa.stat().st_size != value['IPAバイト数'] or hashlib.sha256(ipa.read_bytes()).hexdigest() != value['IPA SHA256']:
        raise RuntimeError('検証後にIPAが変わりました')
    retail_path = validate_retail(ipa, value) if expanded_retail else None
    fifo_counts={'0.16.0':(364,274,128,20,16),'0.17.0':(374,274,128,21,16)}
    if not expanded_retail:
        if not value['成功'] or version not in ('0.12.0','0.13.0','0.14.0','0.15.0','0.16.0','0.17.0') or value['バンドルID']!='dev.orre.nativeprobe': raise RuntimeError('検証済みアプリではありません')
        if version=='0.14.0' and (value.get('FIFO検査数')!=246 or not value.get('FIFO SDK検査数') or value.get('同梱ファイル数')!=16):raise RuntimeError('FIFOの確認記録がありません')
        if version=='0.15.0' and (value.get('FIFO検査数')!=246 or not value.get('FIFO通知保存検査数') or value.get('FIFO SDK数')!=19 or value.get('同梱ファイル数')!=16):raise RuntimeError('SDK通知保存の確認記録がありません')
        if version in fifo_counts:
            counts=tuple(value.get(name) for name in ('FIFO検査数','FIFO SDK検査数','FIFO通知保存検査数','FIFO SDK数','同梱ファイル数'))
            if counts!=fifo_counts[version]:raise RuntimeError('GXとFIFO接続の確認記録がありません')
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
        if retail_path:
            publish_retail(run, checkout, retail_path, ipa, value)
            return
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

def publish_retail(run, checkout, relative, ipa, value):
    directory = checkout / relative
    ipa_path = directory / ipa.name
    report = directory / 'build-report.json'
    if directory.exists():
        if (not ipa_path.is_file() or not report.is_file()
                or hashlib.sha256(ipa_path.read_bytes()).hexdigest() != value['IPA SHA256']):
            raise RuntimeError('同じ配置先の内容が一致しません')
    else:
        directory.mkdir(parents=True)
        shutil.copyfile(ipa, ipa_path)
        report.write_text(json.dumps(value, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
        run(['-C', checkout, 'config', 'user.name', 'Orre Build'])
        run(['-C', checkout, 'config', 'user.email', 'orre-build@users.noreply.github.com'])
        run(['-C', checkout, 'add', '--', relative])
        run(['-C', checkout, 'commit', '-m', '本人専用の原作起動候補を配置'])
        try:
            run(['-C', checkout, 'push', 'origin', 'HEAD:main'])
        except RuntimeError:
            run(['-C', checkout, 'fetch', '--depth=20', 'origin', 'main'])
            run(['-C', checkout, 'rebase', 'FETCH_HEAD'])
            run(['-C', checkout, 'push', 'origin', 'HEAD:main'])
    print(f'本人専用配置を確認しました {relative / ipa.name}', flush=True)


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__); parser.add_argument('--ipa',required=True); parser.add_argument('--report',required=True)
    parser.add_argument('--expanded-retail', action='store_true')
    args=parser.parse_args(); publish(args.ipa,args.report,args.expanded_retail)

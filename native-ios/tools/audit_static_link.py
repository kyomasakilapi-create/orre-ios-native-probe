"""生成済みのXDオブジェクトを厳格にリンクし、未提供のホスト機能を列挙する。

未解決シンボルをスタブやdynamic_lookupで回避しない。アプリを生成・配布する処理ではない。
"""
import argparse
from collections import Counter
import json
from pathlib import Path
import re
import subprocess


def audit(root):
    root = Path(root).resolve()
    llvm = root / 'tools/windows/msys64/llvm-mingw/bin'
    native = Path(__file__).resolve().parents[1]
    output = root / 'build/native-ios-xd-extra'
    clang = llvm / 'clang-19.exe'
    resource = subprocess.check_output([str(clang), '--no-default-config', '-print-resource-dir'], text=True).strip()
    registry = output / 'registry.o'
    result = subprocess.run(list(map(str, [clang, '--no-default-config', '--target=arm64-apple-ios17.4.0', '-O2',
                            '-ffreestanding', '-nostdinc', '-isystem', Path(resource) / 'include',
                            '-I' + str(native / 'core'), '-c', output / 'registry.c', '-o', registry])), capture_output=True)
    (output / 'registry-build.log').write_bytes(result.stdout + result.stderr)
    if result.returncode: raise RuntimeError(result.stderr.decode('utf-8', errors='replace')[-2000:])
    report = json.loads((root / 'reports/native-ios-xd-static-audit.json').read_text(encoding='utf-8'))
    objects = {r['単位']: root / 'build/native-ios-xd-audit' / r['単位'] / 'ios.o'
               for r in report['単位別'] if r['状態'] == 'iOSオブジェクト生成成功'}
    # 実際の上流リンク順で渡す。強い重複定義はエラーにする。
    order = []
    for line in (root / 'build/native-port-xd-pin/build/xd-game/build.ninja').read_text(encoding='utf-8').splitlines():
        if line.startswith('  unit = '):
            name = line.split(' = ', 1)[1]
            if name in objects: order.append(objects[name])
    args = ['-arch', 'arm64', '-platform_version', 'ios', '17.4', '18.5',
            '-e', '_colo_game_main', '--error-limit=0', '-undefined', 'error',
            '-o', str(output / 'link-diagnostic'), *map(str, order), str(registry)]
    response = output / 'link.rsp'
    response.write_text('\n'.join('"' + arg.replace('\\', '/').replace('"', '\\"') + '"' for arg in args) + '\n', encoding='utf-8')
    # lldのドライバー選択はレスポンスファイル展開より前に行われる。
    linked = subprocess.run([str(llvm / 'ld.lld.exe'), '-flavor', 'darwin', '@' + str(response)], capture_output=True)
    log = (linked.stdout + linked.stderr).decode('utf-8', errors='replace')
    (root / 'reports/native-ios-xd-link-diagnostic.log').write_text(log, encoding='utf-8')
    if 'unknown argument' in log or 'unknown file type' in log:
        raise RuntimeError('リンク診断の引数または入力形式を処理できませんでした: ' + log[:600])
    undefined = sorted({name.strip() for name in re.findall(r'error: undefined symbol: (.+)', log)})
    other = Counter(line.split('error: ', 1)[1] for line in log.splitlines() if 'error: ' in line and 'undefined symbol:' not in line)
    summary = {'段階': '既にコンパイル可能な単位と追加データ登録のリンク診断',
               '入力単位数': len(order), '追加登録オブジェクト': True, 'リンク終了コード': linked.returncode,
               '未解決シンボル数': len(undefined), '未解決シンボル': undefined,
               'その他のエラー': dict(other), '制限': '全552単位のコード生成後も、OS・描画等の接続と重複関数の選択が未完成。未解決を隠すオプションやスタブは使わない。'}
    (root / 'reports/native-ios-xd-link-diagnostic.json').write_text(json.dumps(summary, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
    print(json.dumps({k: v for k, v in summary.items() if k != '未解決シンボル'}, ensure_ascii=False, indent=2))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--root', required=True)
    audit(parser.parse_args().root)

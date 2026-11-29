"""固定版Zstandardの展開専用CソースとBSD許諾文をSHA-256で確認して取得する。"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import urllib.request


def fetch(output, local_root=None):
    output = Path(output)
    pins = json.loads(Path(__file__).with_name('zstd-pins.json').read_text(encoding='utf-8-sig'))
    def one(item):
        name, expected = item
        target = output / name
        if local_root:
            data = (Path(local_root) / name).read_bytes().replace(b'\r\n', b'\n')
        elif target.exists():
            data = target.read_bytes()
        else:
            url = f"https://raw.githubusercontent.com/{pins['repository']}/{pins['commit']}/{name}"
            request = urllib.request.Request(url, headers={'User-Agent': 'OrreNativeProbe/0.3'})
            with urllib.request.urlopen(request, timeout=45) as response:
                data = response.read(4 * 1024 * 1024)
        if hashlib.sha256(data).hexdigest() != expected:
            raise RuntimeError('Zstandardの固定SHA-256と一致しません: ' + name)
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
    with ThreadPoolExecutor(max_workers=4) as executor:
        list(executor.map(one, pins['files'].items()))
    notice = b'Zstandard / bundled xxHash\nCopyright (c) Yann Collet - Meta Platforms, Inc\n\n'
    (output / 'ZSTD_LICENSE.txt').write_bytes(notice + (output / 'LICENSE').read_bytes())
    print(f"Zstandard {pins['commit']}の{len(pins['files'])}ファイルとBSD許諾文を確認しました。")


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', required=True)
    parser.add_argument('--local-root')
    args = parser.parse_args()
    fetch(args.output, args.local_root)

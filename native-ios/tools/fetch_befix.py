"""公開済み固定版の変換器だけを取得する。ROMや言語パックは取得しない。"""
import argparse
import hashlib
from pathlib import Path
import urllib.request

COMMIT = "8e2c11e1cfd86ba7ccf0b26bc30808ed4449b316"
# Gitの正規のLF表現。Windows作業ツリーのCRLF表現とはハッシュが異なる。
SHA256 = "7583e4291e8a7923179ed4a7de1b7ec88c836acb66186d4c5b10795aa841f0a0"
URL = "https://git.softwareauralabs.com/chase/pokemon-colosseum/-/raw/" + COMMIT + "/tools/befix.py"

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port-root", required=True)
    args = parser.parse_args()
    destination = Path(args.port_root) / "tools/befix.py"
    if destination.exists():
        content = destination.read_bytes()
    else:
        request = urllib.request.Request(URL, headers={"User-Agent": "OrreNativeProbe/0.1"})
        with urllib.request.urlopen(request, timeout=45) as response:
            content = response.read(1024 * 1024 + 1)
    if hashlib.sha256(content).hexdigest() != SHA256:
        raise SystemExit("固定版変換器のSHA-256が一致しません。処理を停止しました。")
    destination.parent.mkdir(parents=True, exist_ok=True)
    destination.write_bytes(content)
    print("固定版変換器のSHA-256一致を確認しました。")

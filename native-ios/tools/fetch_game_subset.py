"""固定版MIT公開ソースの限定単位を取得する。原作ディスクのデータは取得しない。"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import urllib.request

COMMIT = "c2684d5dfc059603c7cb4c0063a9c383b5de8111"
FILES = {
    "src/hsd/random.c": "9478a0cebb6858790cb8ba9315c8a2b2076e129fb23381a730b1839bbd88ab2d",
    "src/game/gs_math_random_exact_800E0C54.c": "7581aaef7e29e3da362deae904ac26c0787e49d8bf648267774ba74db92e3a23",
    "include/dolphin/types.h": "18f5893ec7140dd90bfd7a91237d996117f5ec08f4d7b82b62a6f6b6809a3be4",
    "LICENSE": "efd57688af76588cbd5b19285134db48d0f1693589d672458d5dcd3d09709c12",
    "config/GC6E01/symbols.txt": "e06a883bef000748d57f12ce75249e1103ba6ba907cf92bc131e77b9cdb3d354",
}


def fetch(output, local_root=None):
    output = Path(output)
    for name, expected in FILES.items():
        target = output / name
        if local_root:
            data = (Path(local_root) / name).read_bytes().replace(b"\r\n", b"\n")
        elif target.exists():
            data = target.read_bytes()
        else:
            url = "https://raw.githubusercontent.com/chasem-dev/pkmn-colosseum/" + COMMIT + "/" + name
            request = urllib.request.Request(url, headers={"User-Agent": "OrreNativeProbe/0.2"})
            with urllib.request.urlopen(request, timeout=45) as response:
                data = response.read(4 * 1024 * 1024)
        if hashlib.sha256(data).hexdigest() != expected:
            raise RuntimeError("固定版公開ソースのハッシュ不一致: " + name)
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
    config = (output / "config/GC6E01/symbols.txt").read_text(encoding="utf-8")
    data_names = ["lbl_80478C90", "lbl_80478C94"]
    function_names = ["GSrand", "fn_800E0C78", "HSD_Rand", "HSD_Randf", "HSD_Randi", "_HSD_RandForgetMemory", "OSGetTime", "fn_801A6990"]
    def address(name):
        match = re.search(r"^" + re.escape(name) + r" = .*?0x([0-9a-fA-F]+)", config, re.M)
        if not match: raise RuntimeError("原作のアドレスが見つかりません: " + name)
        return int(match[1], 16)
    symbols = {"data": {name: address(name) for name in data_names},
               "funcs": {name: address(name) for name in function_names}, "locals": {}}
    (output / "symbols.json").write_text(json.dumps(symbols, indent=2) + "\n", encoding="utf-8")
    (output / "PKMN_COLOSSEUM_LICENSE.txt").write_bytes((output / "LICENSE").read_bytes())
    print("MIT公開ソース5ファイルの固定SHA-256と、データ・関数アドレスを確認しました。")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True)
    parser.add_argument("--local-root")
    args = parser.parse_args()
    fetch(args.output, args.local_root)

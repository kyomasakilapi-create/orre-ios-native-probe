"""Fetch only pinned Zstandard source into a new external directory; no assets."""
import argparse
import hashlib
import json
from pathlib import Path
import urllib.request

REPO=Path(__file__).resolve().parents[1]


def fetch(target):
    target=target.resolve()
    if target.is_relative_to(REPO) or target.exists():
        raise ValueError("Use a new directory outside the repository")
    lock=json.loads((REPO/"prototypes/ios_asset_free/pins.json").read_text(encoding="utf-8"))["zstd"]
    target.mkdir(parents=True)
    for name,expected in lock["files"].items():
        destination=(target/name).resolve()
        if not destination.is_relative_to(target):raise ValueError("Unsafe pinned path")
        with urllib.request.urlopen("https://raw.githubusercontent.com/facebook/zstd/"+lock["commit"]+"/"+name,timeout=40) as source:
            data=source.read(2*1024*1024+1)
        if len(data)>2*1024*1024 or hashlib.sha256(data.replace(b"\r\n",b"\n")).hexdigest()!=expected:
            raise ValueError("Pinned source hash mismatch: "+name)
        destination.parent.mkdir(parents=True,exist_ok=True);destination.write_bytes(data)
    print("PASS: pinned Zstandard sources",len(lock["files"]))


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument("--target",type=Path,required=True)
    fetch(parser.parse_args().target)

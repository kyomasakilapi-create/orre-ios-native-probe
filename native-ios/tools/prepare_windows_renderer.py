"""WindowsのOpenGLビルド用に固定版GX/FIFOの作業コピーを用意する。"""
import argparse
from pathlib import Path

from adapt_metal_renderer import adapt
from fetch_metal_renderer import fetch


def prepare(output, local_root=None, local_archives=None):
    if output.exists():
        raise ValueError('固定描画ソースの出力先には未作成のディレクトリーを指定してください')
    pins = fetch(output, local_root, local_archives)
    adapt(output, pins, bridge=True, fifo=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--local-root', type=Path)
    parser.add_argument('--local-archives', type=Path)
    options = parser.parse_args()
    prepare(options.output, options.local_root, options.local_archives)

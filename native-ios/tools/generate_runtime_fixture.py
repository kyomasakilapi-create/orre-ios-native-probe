"""原作素材を含まない小さなISO試験データを生成する。"""
import argparse
from pathlib import Path
import sys
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tests'))
from test_disc_reference import image

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__); p.add_argument('--output',required=True)
    target=Path(p.parse_args().output); target.parent.mkdir(parents=True,exist_ok=True)
    target.write_bytes(image())

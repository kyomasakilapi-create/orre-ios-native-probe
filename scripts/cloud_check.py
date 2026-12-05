"""Linux・Mac・Windowsで共通の素材不要検査を実行する。"""
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
for name in ('test_extra_data.py', 'test_xd_symbol_refs.py', 'test_machine_representation.py'):
    subprocess.run([sys.executable, '-m', 'unittest', 'discover', '-s', str(ROOT / 'native-ios/tests'), '-p', name], cwd=ROOT, check=True)
print('素材不要の共通検査が成功しました。GPU/iPhone/ゲーム全体の動作検査とは別です。')

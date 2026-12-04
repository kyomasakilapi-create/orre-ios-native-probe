"""GC6E01のDVDInit接続を合成LLVMで検証する。"""
import hashlib
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from colosseum_dvd_providers import DVD_INIT_CALLERS, verify_dvd_init_calls


SOURCE = 'declare dso_local void @DVDInit() #1\n  call void @DVDInit() #2\n'


class ColosseumDvdTests(unittest.TestCase):
    def verify(self, sources):
        with tempfile.TemporaryDirectory() as directory:
            units = {}
            for name, text in sources.items():
                path = Path(directory) / (name + '.ll')
                path.write_bytes(text.encode('utf-8'))
                units[name] = path, hashlib.sha256(path.read_bytes()).hexdigest()
            return verify_dvd_init_calls(units)

    def test_accepts_only_fixed_callers_and_matching_abi(self):
        sources = dict.fromkeys(DVD_INIT_CALLERS, SOURCE)
        self.assertEqual(self.verify(sources), dict.fromkeys(DVD_INIT_CALLERS, 1))
        with self.assertRaisesRegex(ValueError, '呼出元'):
            self.verify({**sources, 'unexpected': SOURCE})
        with self.assertRaisesRegex(ValueError, '呼出元'):
            self.verify({name: SOURCE for name in DVD_INIT_CALLERS if name != 'hsd_initialize'})
        for text, reason in ((SOURCE.replace('void', 'i32'), 'ABI'),
                             (SOURCE + SOURCE, '宣言または呼出し数'),
                             (SOURCE.splitlines()[0], '宣言または呼出し数')):
            with self.subTest(reason=reason), self.assertRaisesRegex(ValueError, reason):
                self.verify({**sources, 'hsd_initialize': text})

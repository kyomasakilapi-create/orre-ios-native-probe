"""GC6E01のDVD初期化とファイル参照を合成LLVMで検証する。"""
import hashlib
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from colosseum_dvd_providers import (DVD_FILE_ABI, DVD_INIT, DVD_INIT_ABI, DVD_INIT_CALLERS,
                                     normalize_auto_fatal_call, verify_dvd_calls)


SOURCE = 'declare dso_local void @DVDInit() #1\n  call void @DVDInit() #2\n'


class ColosseumDvdTests(unittest.TestCase):
    def verify(self, sources, signatures, expected):
        with tempfile.TemporaryDirectory() as directory:
            units = {}
            for name, text in sources.items():
                path = Path(directory) / (name + '.ll')
                path.write_bytes(text.encode('utf-8'))
                units[name] = path, hashlib.sha256(path.read_bytes()).hexdigest()
            return verify_dvd_calls(units, signatures, expected)

    def test_accepts_only_fixed_callers_and_matching_abi(self):
        sources = dict.fromkeys(DVD_INIT_CALLERS, SOURCE)
        signature = {DVD_INIT: DVD_INIT_ABI}
        expected = {DVD_INIT: dict.fromkeys(DVD_INIT_CALLERS, 1)}
        self.assertEqual(self.verify(sources, signature, expected), expected)
        with self.assertRaisesRegex(ValueError, '呼出元'):
            self.verify({**sources, 'unexpected': SOURCE}, signature, expected)
        with self.assertRaisesRegex(ValueError, '呼出元'):
            self.verify({name: SOURCE for name in DVD_INIT_CALLERS if name != 'hsd_initialize'}, signature, expected)
        for text, reason in ((SOURCE.replace('void', 'i32'), 'ABI'),
                             (SOURCE + SOURCE, '宣言または呼出し数'),
                             (SOURCE.splitlines()[0], '宣言または呼出し数')):
            with self.subTest(reason=reason), self.assertRaisesRegex(ValueError, reason):
                self.verify({**sources, 'hsd_initialize': text}, signature, expected)

    def test_two_file_open_calls_and_no_indirect_references(self):
        signatures = {'DVDOpen': DVD_FILE_ABI['DVDOpen']}
        expected = {'DVDOpen': {'file': 2}}
        call = '  %file = call i32 @DVDOpen(ptr %path, ptr %output) #2\n'
        source = 'declare dso_local i32 @DVDOpen(ptr, ptr) #1\n' + call + call
        self.assertEqual(self.verify({'file': source}, signatures, expected), expected)
        with self.assertRaisesRegex(ValueError, '呼出し数'):
            self.verify({'file': source + call}, signatures, expected)
        with self.assertRaises(ValueError):
            self.verify({'file': source, 'alias': '@p = global ptr @DVDOpen\n'}, signatures, expected)

    def test_auto_fatal_return_is_discarded_before_binding_void_provider(self):
        name = 'DVDSetAutoFatalMessaging'
        source = f'''define i32 @GSdvdInit() {{
entry:
  %old = call i32 @{name}(i32 noundef 1) #2
  ret i32 0
}}
declare i32 @{name}(i32)
'''
        updated = normalize_auto_fatal_call(source)
        self.assertIn(f'call void @{name}(i32 noundef 1)', updated)
        expected = {name: {'init': 1}}
        self.assertEqual(self.verify({'init': updated}, {name: DVD_FILE_ABI[name]}, expected), expected)
        with self.assertRaisesRegex(ValueError, '戻り値'):
            normalize_auto_fatal_call(source.replace('ret i32 0', 'ret i32 %old'))

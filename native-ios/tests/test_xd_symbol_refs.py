"""原作アドレスを持つextern宣言について、単位のスコープと固定版照合を試験する。"""
from pathlib import Path
import sys
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from xd_symbol_refs import data_references


class ReferenceTests(unittest.TestCase):
    def test_unit_local_scope(self):
        symbols = {'data': {'same': 0x80300000}, 'funcs': {}, 'locals': {'a.cpp': {'same': 0x80400000, 'private': 0x80400004}}}
        self.assertEqual(data_references(symbols, {}, 'a.cpp')['same'], 0x80400000)
        other = data_references(symbols, {}, 'b.cpp')
        self.assertEqual(other['same'], 0x80300000)
        self.assertNotIn('private', other)

    def test_verified_function_address(self):
        symbols = {'data': {}, 'funcs': {'winMsgDraw': 0x80116BD4}, 'locals': {}}
        self.assertEqual(data_references(symbols, {}, 'game/menuPocketTool.cpp')['winMsgDraw'], 0x80116BD4)
        self.assertNotIn('winMsgDraw', data_references(symbols, {}, 'other.cpp'))

    def test_pin_mismatch_rejected(self):
        symbols = {'data': {}, 'funcs': {'winMsgDraw': 0x80116BD8}, 'locals': {}}
        with self.assertRaisesRegex(ValueError, '固定版XD'):
            data_references(symbols, {}, 'game/menuPocketTool.cpp')


if __name__ == '__main__': unittest.main(verbosity=2)

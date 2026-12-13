"""合成IRでGX FIFOの関数ABIと描画状態型の拒否条件を確認する。"""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from audit_colosseum_gx_fifo import verify_fifo_abi


TYPE = '''target datalayout = "e-m:o-i64:64-i128:128-n32:64-S128-Fn32"
target triple = "arm64-apple-ios17.4.0"
%"struct.gx::State" = type { i32, ptr }
'''
IMPORTS = TYPE + '''@_ZN2gx1gE = external global %"struct.gx::State", align 8
declare void @_ZN2gx7writeBPEj(i32)
declare void @_ZN2gx7writeCPEhj(i8 zeroext, i32)
declare void @_ZN2gx7writeXFEtjPKj(i16 zeroext, i32, ptr)
'''
PROVIDER = TYPE + '''@_ZN2gx1gE = global %"struct.gx::State" zeroinitializer, align 16
define void @_ZN2gx7writeBPEj(i32 %word) {
  ret void
}
define void @_ZN2gx7writeCPEhj(i8 zeroext %addr, i32 %word) {
  ret void
}
define void @_ZN2gx7writeXFEtjPKj(i16 zeroext %addr, i32 %count, ptr %data) {
  ret void
}
'''


class ColosseumGxFifoTests(unittest.TestCase):
    def test_matches_exported_functions_and_aligned_state(self):
        self.assertEqual(verify_fifo_abi(IMPORTS, PROVIDER),
                         {'function_count': 3, 'state_required_alignment': 8, 'state_provided_alignment': 16})

    def test_rejects_layout_alignment_and_callable_abi_changes(self):
        for old, new, message in (
            ('type { i32, ptr }', 'type { i64, ptr }', '描画状態型'),
            ('align 16', 'align 4', 'アラインメント'),
            ('i16 zeroext %addr', 'i16 signext %addr', '呼出ABI'),
            ('define void @_ZN2gx7writeBPEj', 'define internal void @_ZN2gx7writeBPEj', '呼出ABI'),
        ):
            with self.subTest(new=new), self.assertRaisesRegex(ValueError, message):
                verify_fifo_abi(IMPORTS, PROVIDER.replace(old, new))

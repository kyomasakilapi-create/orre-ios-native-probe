"""ROM不要のGC6E01静的接続に使う合成入力。"""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from build_colosseum_aliases import bindings
from extra_data import packed_bytes
from prepare_static_link import keep_colosseum_hsd
from rewrite_ios_ir import rewrite


class ColosseumStaticTests(unittest.TestCase):
    def test_private_byte_array(self):
        source = r'@s = private unnamed_addr constant [4 x i8] c"ab\\\00", align 1'
        self.assertEqual(packed_bytes(source), (b'ab\\\0', 1))
        with self.assertRaises(ValueError):
            packed_bytes(source.replace('[4 x i8]', '[3 x i8]'))

    def test_rel_address_needs_its_placement(self):
        source = '''@data = external global i8
define i8 @f() {
entry:
  %value = load i8, ptr @data
  ret i8 %value
}
'''
        address = 0x81C00100
        with self.assertRaises(ValueError):
            rewrite(source, {'data': address})
        with self.assertRaises(ValueError):
            rewrite(source, {'data': address}, rel_ranges=((address + 4, address + 64),))
        result = rewrite(source, {'data': address}, rel_ranges=((address, address + 4),))
        self.assertIn('@orre_guest_base', result)

    def test_only_matching_alias_and_call_type_bind(self):
        source = '''declare i32 @correct__c1(ptr)
declare i32 @mismatched__c2(i32)
declare i32 @wrongcall__c3(ptr)
define i32 @correct(ptr %arg) {
  ret i32 1
}
define i32 @mismatched(ptr %arg) {
  ret i32 2
}
define i32 @wrongcall(ptr %arg) {
  ret i32 3
}
define i32 @use(ptr %arg) {
  %correct = call i32 @correct__c1(ptr %arg)
  %wrong = call i32 @wrongcall__c3(i32 1)
  ret i32 %correct
}
'''
        cases = {'correct__c1': 'correct', 'mismatched__c2': 'mismatched', 'wrongcall__c3': 'wrongcall',
                 'unavailable__c4': 'unavailable'}
        selected, pending = bindings(cases, [source])
        self.assertEqual(set(selected), {'correct__c1'})
        self.assertEqual(pending, {'mismatched__c2': 'unequal_abi', 'wrongcall__c3': 'unsupported_reference',
                                   'unavailable__c4': 'missing_provider'})

    def test_hsd_keeps_retail_prototypes(self):
        original = '''define void @fn_80193AF0(ptr %mem, i32 %size) {
  ret void
}
define ptr @fn_80193B10(i32 %size) {
  ret ptr null
}
'''
        extra = '''define void @fn_80193AF0(ptr %cls) {
  ret void
}
define void @fn_80193B10(ptr %info) {
  ret void
}
'''
        use = '''declare ptr @fn_80193B10(i32)
define ptr @use() {
  %mem = call ptr @fn_80193B10(i32 12)
  ret ptr %mem
}
'''
        sources = {'hsd_class': original, 'port_hsd_class_extra': extra, 'test': use}
        symbols = {'fn_80193AF0': 0x80193AF0, 'fn_80193B10': 0x80193B10}
        result = keep_colosseum_hsd(sources, symbols, '')
        self.assertEqual(result['hsd_class'], original)
        self.assertEqual(result['test'], use)
        self.assertFalse(result['port_hsd_class_extra'].strip())
        with self.assertRaisesRegex(ValueError, '追加定義が参照'):
            keep_colosseum_hsd({**sources, 'port_hsd_class_extra': extra + '@fn = global ptr @fn_80193B10\n'},
                               symbols, '')
        with self.assertRaisesRegex(ValueError, '呼び出しまたは参照'):
            keep_colosseum_hsd({**sources, 'test': use.replace('i32 12', 'ptr null')}, symbols, '')

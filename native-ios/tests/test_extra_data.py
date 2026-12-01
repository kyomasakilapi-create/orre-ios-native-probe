"""追加データの配置・再配置の既知値と、未対応初期値の拒否を確認する。"""
from pathlib import Path
import struct
import sys
import unittest
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from extra_data import ExtraPool, packed_bytes


def string(name, value):
    return f'@{name} = private constant <{{ [{len(value)} x i8] }}> <{{ [{len(value)} x i8] c"{value}" }}>, align 1\n'


class ExtraDataTests(unittest.TestCase):
    def test_literal_and_pointer_known_bytes(self):
        pool = ExtraPool()
        pool.collect('u', '@text = private constant <{ [4 x i8] }> <{ [4 x i8] c"abc\\00" }>, align 1\n'
                     '@slot = internal global <{ i32 }> <{ i32 0 }>, align 4\n'
                     '@fx = internal constant { ptr, ptr } { ptr getelementptr (i8, ptr @slot, i32 0), ptr @text }, section "colo_fixups", align 8\n', {})
        pool.finalize()
        self.assertEqual(bytes(pool.blob), b'abc\0\x10\0\0\0')
        self.assertEqual(pool.modules['u']['data']['slot'].address, 0x10000004)

    def test_bad_llvm_escape(self):
        with self.assertRaises(ValueError): packed_bytes('@a = private constant <{ [1 x i8] }> <{ [1 x i8] c"\\GG" }>, align 1')

    def test_wrong_size(self):
        with self.assertRaises(ValueError): packed_bytes('@a = private constant <{ [2 x i8] }> <{ [2 x i8] c"abc" }>, align 1')

    def test_nonzero_native_integer_rejected(self):
        with self.assertRaises(ValueError): packed_bytes('@a = private global <{ i32 }> <{ i32 42 }>, align 4')

    def test_size_limit(self):
        with self.assertRaises(ValueError): packed_bytes('@a = private global <{ [16777217 x i8] }> <{ [16777217 x i8] zeroinitializer }>, align 4')

    def test_strong_definition_collision(self):
        pool = ExtraPool(); line = '@a = global <{ i32 }> <{ i32 0 }>, align 4\n'
        pool.collect('one', line, {})
        with self.assertRaises(ValueError): pool.collect('two', line, {})

    def test_odr_first_initializer_wins(self):
        pool = ExtraPool()
        line = '@slot = weak_odr global <{ i32 }> <{ i32 0 }>, align 4\n'
        fix = '@fx = internal constant { ptr, ptr } { ptr getelementptr (i8, ptr @slot, i32 0), ptr @text }, section "colo_fixups", align 8\n'
        for unit in ['one', 'two']: pool.collect(unit, string('text', 'same') + line + fix, {})
        pool.finalize()
        first = pool.modules['one']['data']['text'].address
        slot = pool.modules['one']['data']['slot'].address - 0x10000000
        self.assertEqual(struct.unpack_from('>I', pool.blob, slot)[0], first)
        self.assertEqual(pool.modules['one']['data']['slot'].address, pool.modules['two']['data']['slot'].address)

    def test_unknown_data_is_not_a_function(self):
        pool = ExtraPool()
        pool.collect('u', '@slot = internal global <{ i32 }> <{ i32 0 }>, align 4\n'
                     '@missing = external global i32\n'
                     '@fx = internal constant { ptr, ptr } { ptr getelementptr (i8, ptr @slot, i32 0), ptr @missing }, section "colo_fixups", align 8\n', {})
        with self.assertRaisesRegex(ValueError, '関数宣言もない'): pool.finalize()

    def test_external_function_requires_real_provider(self):
        pool = ExtraPool(); pool.collect('u', 'declare void @required()\n', {})
        self.assertEqual(pool.address('u', 'required'), 0x12000000)
        self.assertIn('ORRE_LABEL("required")', pool.registry_c())

    def test_function_value_inside_code_gets_logical_id(self):
        pool = ExtraPool()
        pool.collect('u', 'define internal void @callback() {\n  ret void\n}\n'
                     'declare void @register_callback(ptr)\n'
                     'define void @entry() {\n  call void @callback()\n  call void @register_callback(ptr @callback)\n  ret void\n}\n', {})
        text, _, _ = pool.prepare('u')
        self.assertIn('ptr inttoptr (i32 301989888 to ptr)', text)
        native = pool.functions[('u','callback')][1]
        self.assertIn('define hidden void @'+native+'()', text)
        self.assertIn('call void @'+native+'()', text)
        self.assertIn('ORRE_LABEL("'+native+'")', pool.registry_c())

    def test_direct_call_and_function_value_on_same_line(self):
        pool=ExtraPool(); pool.collect('u','declare void @consumer(ptr)\n'
            'define void @entry() {\n  call void @consumer(ptr @consumer)\n  ret void\n}\n',{})
        text,_,_=pool.prepare('u')
        self.assertIn('call void @consumer(ptr inttoptr (i32 301989888 to ptr))',text)

    def test_known_function_value_keeps_retail_address(self):
        pool = ExtraPool()
        pool.collect('u','declare void @known()\ndeclare void @register_callback(ptr)\n'
                     'define void @entry() {\n  call void @register_callback(ptr @known)\n  ret void\n}\n', {'known':0x80003100})
        text,_,_=pool.prepare('u')
        self.assertIn('ptr inttoptr (i32 2147496192 to ptr)',text)
        self.assertEqual(len(pool.functions),0)

    def test_destructor_variants_do_not_share_the_retail_address(self):
        pool = ExtraPool()
        deleting, base = '_ZN4TestD0Ev', '_ZN4TestD2Ev'
        pool.collect('u', '@vtable = global <{ i32, i32 }> <{ i32 0, i32 0 }>, align 4\n'
                     f'@fx0 = internal constant {{ ptr, ptr }} {{ ptr getelementptr (i8, ptr @vtable, i32 0), ptr @{deleting} }}, section "colo_fixups", align 8\n'
                     f'@fx1 = internal constant {{ ptr, ptr }} {{ ptr getelementptr (i8, ptr @vtable, i32 4), ptr @{base} }}, section "colo_fixups", align 8\n'
                     f'declare void @{deleting}(ptr)\ndeclare void @{base}(ptr)\n',
                     {deleting: 0x801278cc, base: 0x801278cc})
        pool.finalize()
        self.assertEqual(struct.unpack('>II', pool.blob), (0x12000000, 0x12000004))
        registry = pool.registry_c()
        self.assertIn(f'ORRE_LABEL("{deleting}")', registry)
        self.assertIn(f'ORRE_LABEL("{base}")', registry)

    def test_bad_constructor_signature(self):
        pool = ExtraPool(); pool.collect('u', '@ctor = internal constant ptr @bad, section "colo_ctors", align 4\n'
                                        'define void @bad(i32 %x) {\nret void\n}\n', {})
        with self.assertRaisesRegex(ValueError, 'シグネチャー'): pool.prepare('u')

    def test_cross_unit_shared_reference(self):
        pool = ExtraPool()
        pool.collect('one', '@shared = global <{ i32 }> <{ i32 0 }>, align 4\n', {})
        pool.collect('two', '@shared = external dso_local global i32\n', {})
        text, addresses, aliases = pool.prepare('two')
        self.assertEqual(addresses['shared'], 0x10000000)
        self.assertEqual(text.count('@shared ='), 1)


if __name__ == '__main__': unittest.main(verbosity=2)

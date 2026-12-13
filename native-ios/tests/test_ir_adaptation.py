"""動的データ参照を含むIRを実際にiOS ARM64オブジェクトへコンパイルする回帰試験。"""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from rewrite_ios_ir import bind_render_pre_update_timing, rewrite, rewrite_musyx_interpolation
from build_symbol_bindings import bind_pad_latch


class AdaptationTests(unittest.TestCase):
    def compile_ir(self, body, data_symbols=None, **options):
        root = Path(__file__).resolve().parents[2]
        compiler = (root / 'tools/windows/msys64/llvm-mingw/bin/clang-19.exe') if sys.platform == 'win32' else subprocess.check_output(['xcrun', '--find', 'clang'], text=True).strip()
        output = root / 'build/native-ios-ir-tests'
        output.mkdir(parents=True, exist_ok=True)
        text = rewrite('target triple = "arm64-apple-macos11.0-elf"\n@state = external global [2 x i32]\n' + body,
                       {'state': 0x80004100, **(data_symbols or {})}, allow_dispatch=True, **options)
        with tempfile.TemporaryDirectory(dir=output) as temporary:
            directory = Path(temporary).resolve()
            self.assertTrue(directory.is_relative_to(output.resolve()))
            ir, obj = directory / 'test.ll', directory / 'test.o'
            ir.write_text(text, encoding='utf-8', newline='\n')
            result = subprocess.run([str(compiler), '--target=arm64-apple-ios17.4.0', '-Wno-override-module',
                                     '-O2', '-c', str(ir), '-o', str(obj)], capture_output=True, text=True)
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertEqual(struct.unpack_from('<II', obj.read_bytes()), (0xfeedfacf, 0x0100000c))
        return text

    def test_global_gep(self):
        self.compile_ir('''define i32 @f() {
entry:
  %value = load i32, ptr getelementptr ([2 x i32], ptr @state, i32 0, i32 1), align 4
  ret i32 %value
}
''')

    def test_nested_pointer_expression(self):
        self.compile_ir('''define i64 @f() {
entry:
  ret i64 ptrtoint (ptr getelementptr ([2 x i32], ptr @state, i32 0, i32 1) to i64)
}
''')

    def test_phi_data_pointer(self):
        self.compile_ir('''define ptr @f(i1 %flag) {
entry:
  br i1 %flag, label %yes, label %no
yes:
  br label %end
no:
  br label %end
end:
  %value = phi ptr [ getelementptr ([2 x i32], ptr @state, i32 0, i32 1), %yes ], [ null, %no ]
  ret ptr %value
}
''')

    def test_comdat_odr(self):
        self.compile_ir('''$f = comdat any
define weak_odr i32 @f() comdat($f) {
entry:
  ret i32 123
}
''')

    def test_rejects_incompatible_comdat(self):
        with self.assertRaisesRegex(ValueError, 'COMDAT'):
            rewrite('$f = comdat largest\ndefine weak_odr i32 @f() comdat($f) {\nret i32 1\n}\n')

    def test_rejects_non_odr_comdat(self):
        with self.assertRaisesRegex(ValueError, 'ODR'):
            rewrite('$f = comdat any\ndefine i32 @f() comdat($f) {\nret i32 1\n}\n')

    def test_cpp_quoted_type_gep(self):
        self.compile_ir('''%"struct.(anonymous namespace)::Item" = type { i32, i32 }
define i32 @f() {
entry:
  %v = load i32, ptr getelementptr (%"struct.(anonymous namespace)::Item", ptr @state, i32 0, i32 1)
  ret i32 %v
}
''')

    def test_startup_code_section(self):
        self.compile_ir('''define void @f() section ".text.startup" {
entry:
  ret void
}
''')

    def test_real_integer_mask_is_not_a_pointer(self):
        text = self.compile_ir('''define i64 @f(i64 %flag) {
entry:
  %value = or i64 %flag, 1099511627776
  ret i64 %value
}
''')
        self.assertIn('%value = or i64 %flag, 1099511627776', text)

    def test_uncached_address_arithmetic_survives_adaptation(self):
        text = self.compile_ir('''define i32 @read_alias(ptr %cached) {
entry:
  %uncached = getelementptr i8, ptr %cached, i32 1073741824
  %value = load i32, ptr %uncached, align 4
  ret i32 %value
}
define i32 @restore_cached_word(i32 %uncached) {
entry:
  %cached = sub i32 %uncached, 1073741824
  ret i32 %cached
}
''')
        self.assertIn('getelementptr i8, ptr %cached, i32 1073741824', text)
        self.assertIn('sub i32 %uncached, 1073741824', text)

    def test_render_pre_update_is_measured_around_the_original_call(self):
        fixture = '''declare void @_Z28GSgfxRenderModuleDoPreUpdatef(float noundef)
define void @GSgfxRender(float %delta) {
entry:
  call void @_Z28GSgfxRenderModuleDoPreUpdatef(float noundef %delta) #1
  ret void
}
attributes #1 = { nounwind }
'''
        changed = bind_render_pre_update_timing(fixture)
        self.assertLess(changed.index('call i32 @orre_xd_render_pre_update_begin'),
                        changed.index('call void @_Z28GSgfxRenderModuleDoPreUpdatef'))
        self.assertLess(changed.index('call void @_Z28GSgfxRenderModuleDoPreUpdatef'),
                        changed.index('call void @orre_xd_render_pre_update_end'))
        self.compile_ir(changed)
        with self.assertRaisesRegex(ValueError, '描画前更新'):
            bind_render_pre_update_timing(changed)

    def test_pad_latch_is_after_sample_copy_before_interrupts(self):
        fixture = '''declare ptr @memcpy(ptr, ptr, i32)
declare i32 @OSRestoreInterrupts(i32)
define i32 @GSinputRead(i32 noundef %pad) {
entry:
  %cur2 = alloca [12 x i8]
  %raw = alloca [12 x i8]
  %copy = call ptr @memcpy(ptr noundef %cur2, ptr noundef %raw, i32 noundef 12)
  %restore = call i32 @OSRestoreInterrupts(i32 1)
  ret i32 %restore
}
'''
        changed = bind_pad_latch(fixture)
        copy = changed.index('%copy = call ptr @memcpy')
        latch = changed.index('call void @orre_xd_pad_latched(i32 %pad)')
        restore = changed.index('%restore = call i32 @OSRestoreInterrupts')
        self.assertLess(copy, latch)
        self.assertLess(latch, restore)
        self.compile_ir(changed)
        with self.assertRaises(ValueError):
            bind_pad_latch(fixture.replace('i32 noundef 12', 'i32 noundef 8'))

    def test_musyx_linear_interpolation_widens_before_shift(self):
        fixture = '''define i32 @mix_voice(i32 %left, i32 %right, i32 %phase) nounwind {
entry:
  %sub = sub i32 %right, %left
  %product = mul i32 %sub, %phase
  %scaled = ashr i32 %product, 16
  %sample = add i32 %left, %scaled
  ret i32 %sample
}
'''
        changed = rewrite_musyx_interpolation(fixture + fixture.replace('@mix_voice', '@other'))
        self.assertIn('%orre.musyx.difference = sext i32 %sub to i64', changed)
        self.assertIn('%orre.musyx.fraction = zext i32 %phase to i64', changed)
        self.assertIn('%orre.musyx.term = ashr i64 %orre.musyx.product, 16', changed)
        self.assertIn('%scaled = trunc i64 %orre.musyx.term to i32', changed)
        self.assertIn(fixture.replace('@mix_voice', '@other'), changed)
        self.compile_ir(changed)
        with self.assertRaisesRegex(ValueError, '線形補間'):
            rewrite_musyx_interpolation(fixture.replace('%product, 16', '%product, 15'))

    def test_function_alias(self):
        self.compile_ir('''@alias_f = alias i32 (), ptr @f
define i32 @f() {
entry:
  ret i32 123
}
''', function_aliases={'alias_f'})

    def test_external_constant(self):
        self.compile_ir('''@other = external dso_local unnamed_addr constant [2 x i32], align 4
define i32 @f() {
entry:
  %v = load i32, ptr @other
  ret i32 %v
}
''', data_symbols={'other': 0x80005000})

    def test_inrange_dynamic_gep(self):
        self.compile_ir('''define ptr @f() {
entry:
  ret ptr getelementptr inbounds inrange(-8, 8) ([2 x i32], ptr @state, i32 0, i32 1)
}
''')


    def test_raw_mem1_copy_operands_and_callback_ids(self):
        text = self.compile_ir('''declare ptr @memcpy(ptr, ptr, i32)
declare void @llvm.memmove.p0.p0.i32(ptr, ptr, i32, i1 immarg)
declare void @register_callback(ptr)
define void @copy() {
entry:
  call ptr @memcpy(ptr inttoptr (i32 2147484416 to ptr), ptr inttoptr (i32 -2147471104 to ptr), i32 4)
  call void @llvm.memmove.p0.p0.i32(ptr @state, ptr inttoptr (i32 2147496192 to ptr), i32 4, i1 false)
  call void @register_callback(ptr inttoptr (i32 2147496192 to ptr))
  ret void
}
''')
        self.assertRegex(text, r'call ptr @memcpy\(ptr %orre\.ios\.\d+, ptr %orre\.ios\.\d+, i32 4\)')
        self.assertRegex(text, r'call void @llvm\.memmove\.p0\.p0\.i32\(ptr %orre\.ios\.\d+, ptr %orre\.ios\.\d+,')
        self.assertIn('call void @register_callback(ptr inttoptr (i32 2147496192 to ptr))', text)

    def test_musyx_linear_interpolation_widens_before_shift(self):
        fixture = '''define i32 @mix_voice(i32 %left, i32 %right, i32 %phase) nounwind {
entry:
  %sub = sub i32 %right, %left
  %product = mul i32 %sub, %phase
  %scaled = ashr i32 %product, 16
  %sample = add i32 %left, %scaled
  ret i32 %sample
}
'''
        changed = rewrite_musyx_interpolation(fixture + fixture.replace('@mix_voice', '@other'))
        self.assertIn('%orre.musyx.difference = sext i32 %sub to i64', changed)
        self.assertIn('%orre.musyx.fraction = zext i32 %phase to i64', changed)
        self.assertIn('%orre.musyx.term = ashr i64 %orre.musyx.product, 16', changed)
        self.assertIn('%scaled = trunc i64 %orre.musyx.term to i32', changed)
        self.assertIn(fixture.replace('@mix_voice', '@other'), changed)
        self.compile_ir(changed)
        with self.assertRaisesRegex(ValueError, '線形補間'):
            rewrite_musyx_interpolation(fixture.replace('%product, 16', '%product, 15'))



if __name__ == '__main__':
    unittest.main(verbosity=2)

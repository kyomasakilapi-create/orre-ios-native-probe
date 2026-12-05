from pathlib import Path
import sys
import unittest

TOOLS = Path(__file__).resolve().parents[1] / 'tools'
sys.path.insert(0, str(TOOLS))
from audit_guest_addresses import ir_rows, source_rows
from audit_machine_representation import Findings, SOURCE_IGNORED, SOURCE_RULES, scan_ir


class MachineRepresentationAudit(unittest.TestCase):
    def test_endian_and_pointer_dispositions(self):
        body = '''define dereferenceable(8) ptr @abi(ptr %p) {
  %host = load i64, ptr @orre_guest_base, align 8
  %word = ptrtoint ptr %p to i32
  %wide = zext i32 %word to i64
  %address = add i64 %host, %wide
  %safe = select i1 false, i64 0, i64 %address
  %data = inttoptr i64 %safe to ptr
  %value = load i32, ptr %data, align 2
  %swapped = call i32 @llvm.bswap.i32(i32 %value)
  %float = load float, ptr %data, align 4
  %bits = bitcast float %float to i32
  %converted = call i32 @llvm.bswap.i32(i32 %bits)
  %back = bitcast i32 %converted to float
  store float %back, ptr %data, align 4
  store i32 -1, ptr %data, align 4
  %literalSwap = call i32 @llvm.bswap.i32(i32 12)
  %other = load i32, ptr %p, align 4
  %literal = load i32, ptr inttoptr (i32 16720 to ptr), align 4
  call void @consume(ptr inttoptr (i32 16720 to ptr))
  %roundtrip = ptrtoint ptr inttoptr (i32 16720 to ptr) to i32
  %physical = getelementptr i8, ptr %data, i32 1073741824
  %castback = ptrtoint ptr %physical to i32
  %reverted = sub i32 %castback, 1073741824
  ret ptr %data
}
'''
        findings = Findings()
        self.assertEqual(scan_ir(body, 'synthetic', findings), 1)
        expected = {
            'dynamic_guest_base': 1, 'scalar_mem_host_base': 1, 'scalar_mem_swapped': 3,
            'scalar_mem_unpaired': 2, 'scalar_mem_byte_invariant': 1, 'under_aligned': 1, 'ptr_word_rebased': 1,
            'literal_ptr_memory': 1, 'literal_ptr_argument': 1, 'literal_roundtrip': 1,
            'alias_address': 2, 'ptr_word_other': 2, 'bswap': 3,
        }
        self.assertEqual(dict(findings.counts), expected)
        self.assertEqual(findings.details['literal_ptr_memory'][0]['関数'], 'abi')
        self.assertEqual(findings.details['literal_ptr_memory'][0]['論理値'], '00004150')

    def test_arithmetic_dispositions(self):
        body = '''define i32 @arithmetic(i32 %input) {
  %wrapped = mul nuw nsw i32 %input, 65535
  %partial = ashr i32 %wrapped, 16
  %masked = and i32 %input, 31
  %bounded = shl i32 %partial, %masked
  %unproven = shl i32 %partial, %input
  %invalid = lshr i32 %partial, 32
  %result = trunc i64 459392 to i32
  ret i32 %result
}
'''
        findings = Findings()
        self.assertEqual(scan_ir(body, 'synthetic', findings), 1)
        self.assertEqual(dict(findings.counts), {
            'nsw': 1, 'nuw': 1, 'shift_proven_range': 2, 'shift_constant_outside': 1,
            'shift_review': 1, 'multiply_then_shift32': 1, 'multiply_range_unknown': 1, 'wide_word': 1,
        })

    def test_signed_product_bounds(self):
        body = '''define i32 @product(i16 %start, i16 %end, i32 %phase) {
  %a = sext i16 %start to i32
  %b = sext i16 %end to i32
  %difference = sub i32 %b, %a
  %fraction = and i32 %phase, 65535
  %wide = mul i32 %difference, %fraction
  %one = ashr i32 %wide, 16
  %bounded = mul i32 %b, %fraction
  %two = ashr i32 %bounded, 16
  ret i32 %two
}
'''
        findings = Findings()
        scan_ir(body, 'synthetic', findings)
        self.assertEqual(findings.counts['multiply_range_fits_word'], 1)
        self.assertEqual(findings.counts['multiply_range_may_exceed_word'], 1)
        self.assertEqual(findings.details['multiply_range_may_exceed_word'][0]['推定値域'], [-65535**2, 65535**2])

    def test_source_lexical_candidates(self):
        code = SOURCE_IGNORED.sub(' ', '''/* OSCachedToUncached */
            const char *comment = R"(OSCachedToUncached(base))";
            size_t width = 4; void *raw = OSCachedToUncached(memory);''')
        self.assertEqual(len(SOURCE_RULES['キャッシュ別名候補'].findall(code)), 1)
        self.assertEqual(len(SOURCE_RULES['ホストABIで幅が変わり得る型名'].findall(code)), 1)


class AddressAudit(unittest.TestCase):
    def test_direct_access_and_helper_widths(self):
        register = 0xcc003014 - (1 << 32)
        body = f'''define void @io(i32 %port) {{
  %read = load volatile i32, ptr inttoptr (i32 {register} to ptr), align 4
  %fixed = call i32 @orre_xd_mmio_read32(i32 noundef {register})
  %dynamic = call i16 @colo_mmio_read16(i32 %port)
  call void @orre_xd_wgpipe_i8(i8 64)
  ret void
}}
'''
        rows = list(ir_rows('synthetic', body))
        self.assertEqual([(row['扱い'], row.get('値'), row.get('幅')) for row in rows], [
            ('固定ロード・ストア', '0xCC003014', None),
            ('固定MMIOヘルパー', '0xCC003014', 32),
            ('動的MMIOヘルパー', None, 16),
            ('GX書込ヘルパー', '0xCC008000', 8),
        ])

    def test_source_preserves_alias_and_register_locations(self):
        body = '''/* 0xcc003014 */
void *memory = (char *)0xc0000100;
unsigned flags = 0x40000000;
void *reg = (volatile unsigned *)0xcc003014;'''
        rows = list(source_rows('xd', 'fixture.c', body, None))
        self.assertEqual([(row['行'], row['分類'], row['扱い']) for row in rows], [
            (2, '非キャッシュMEM1候補', '明示的なアドレス式'),
            (3, 'セグメント演算候補', '用途未確定'),
            (4, 'MMIOレジスター候補', '明示的なアドレス式'),
        ])


if __name__ == '__main__':
    unittest.main()

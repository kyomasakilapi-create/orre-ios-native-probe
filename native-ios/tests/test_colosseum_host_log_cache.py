"""合成IRでGC6E01のログとキャッシュ反映の接続を検査する。"""
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from colosseum_host_log_cache import (LEGACY_UNIT, build_host_log_cache_providers,
                                     isolate_provider, verify_imports)


LEGACY = '''declare dso_local void @DCFlushRange(...) #1
  call void (ptr, i32) @DCFlushRange(ptr noundef %bytes, i32 noundef %count) #2
'''
TYPED = '''declare dso_local void @OSReport(ptr noundef, ...) #3
declare dso_local void @colo_log(ptr noundef, ...) #3
declare void @DCFlushRange(ptr noundef, i32 noundef) #1
declare void @DCFlushRangeNoSync(ptr noundef, i32 noundef) #1
declare void @DCStoreRange(ptr noundef, i32 noundef) #1
declare void @DCStoreRangeNoSync(ptr noundef, i32 noundef) #1
declare void @DCInvalidateRange(ptr noundef, i32 noundef) #1
  call void (ptr, ...) @OSReport(ptr noundef %format, i32 noundef %tag, double noundef %value) #2
  call void (ptr, ...) @colo_log(ptr noundef %format, i32 noundef %tag) #2
  call void @DCFlushRange(ptr noundef %bytes, i32 noundef %count) #2
  call void @DCFlushRangeNoSync(ptr noundef %bytes, i32 noundef %count) #2
  call void @DCStoreRange(ptr noundef %bytes, i32 noundef %count) #2
  call void @DCStoreRangeNoSync(ptr noundef %bytes, i32 noundef %count) #2
  call void @DCInvalidateRange(ptr noundef %bytes, i32 noundef %count) #2
'''
PROVIDER = '''@__stderrp = external global ptr
@.message = private constant [2 x i8] c".\\00"
declare void @GXPC_InvalidateRange(ptr, i32)
define void @OSReport(ptr noundef %format, ...) {
  call void (ptr, ...) @colo_log(ptr %format)
  ret void
}
define void @DCFlushRange(ptr noundef %bytes, i32 noundef %count) {
  call void @GXPC_InvalidateRange(ptr %bytes, i32 %count)
  ret void
}
define void @DCFlushRangeNoSync(ptr noundef %bytes, i32 noundef %count) {
  call void @GXPC_InvalidateRange(ptr %bytes, i32 %count)
  ret void
}
define void @DCStoreRange(ptr noundef %bytes, i32 noundef %count) {
  call void @GXPC_InvalidateRange(ptr %bytes, i32 %count)
  ret void
}
define void @DCStoreRangeNoSync(ptr noundef %bytes, i32 noundef %count) {
  call void @GXPC_InvalidateRange(ptr %bytes, i32 %count)
  ret void
}
define void @DCInvalidateRange(ptr noundef %bytes, i32 noundef %count) {
  fence acquire
  ret void
}
define void @colo_log(ptr noundef %format, ...) {
  ret void
}
declare void @abort()
define void @port_ptr32_trap(ptr noundef %pointer) {
  call void @abort()
  unreachable
}
define void @unused() {
  ret void
}
'''


class HostLogCacheTests(unittest.TestCase):
    def test_preserves_typed_calls_and_normalizes_only_pinned_declaration(self):
        self.assertEqual(verify_imports('typed', TYPED), (
            TYPED, {'OSReport': 1, 'DCFlushRange': 1, 'DCFlushRangeNoSync': 1,
                    'DCStoreRange': 1, 'DCStoreRangeNoSync': 1, 'DCInvalidateRange': 1, 'colo_log': 1}, True))
        revised, counts, seen = verify_imports(LEGACY_UNIT, LEGACY)
        self.assertEqual(revised, LEGACY.replace('@DCFlushRange(...)', '@DCFlushRange(ptr, i32)'))
        self.assertEqual(counts, {'OSReport': 0, 'DCFlushRange': 1, 'DCFlushRangeNoSync': 0,
                                  'DCStoreRange': 0, 'DCStoreRangeNoSync': 0, 'DCInvalidateRange': 0, 'colo_log': 0})
        self.assertTrue(seen)

    def test_rejects_new_legacy_sites_and_incompatible_calls(self):
        for unit, text in (
            ('other', LEGACY),
            (LEGACY_UNIT, LEGACY.replace('call void (ptr, i32)', 'call void')),
            ('log_call', TYPED.replace('call void (ptr, ...)', 'call void')),
            ('log_value', TYPED.replace('double noundef %value', 'float noundef %value')),
            ('flush_call', TYPED.replace('i32 noundef %count', 'i64 noundef %count')),
            ('unsupported_reference', '@f = global ptr @OSReport\n'),
        ):
            with self.subTest(unit=unit), self.assertRaises(ValueError):
                verify_imports(unit, text)

    def test_keeps_actual_dependencies_and_restricts_exports(self):
        self.assertEqual(isolate_provider(PROVIDER), PROVIDER.replace('define void @unused',
                                                                    'define internal void @unused'))
        for invalid in (PROVIDER.replace('define void @OSReport', 'define weak void @OSReport'),
                        PROVIDER.replace('ptr noundef %format, ...', 'i32 noundef %format, ...', 1),
                        PROVIDER.replace('i32 noundef %count', 'i64 noundef %count', 1),
                        PROVIDER.replace('ptr noundef %pointer', 'i32 noundef %pointer'),
                        PROVIDER + '@unexpected = global i32 0\n'):
            with self.subTest(invalid=invalid), self.assertRaises(ValueError):
                isolate_provider(invalid)

    def test_rejects_unverified_original_ir(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            provider = path / 'host_compat.ll'
            provider.write_text(PROVIDER, encoding='utf-8')
            source = path / 'ios.ll'
            source.write_text(TYPED, encoding='utf-8')
            with patch('colosseum_host_log_cache.compile_abi_sources', return_value=[(None, provider)]):
                with self.assertRaisesRegex(ValueError, 'ハッシュ'):
                    build_host_log_cache_providers({'typed': (source, 'invalid')}, path, path, path, [], path, path)

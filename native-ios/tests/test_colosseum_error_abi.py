"""例外コールバックの固定版照合を自作LLVM入力で確認する。"""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from build_colosseum_registry import registry_source
from colosseum_error_abi import CALLBACK, CALLBACK_ADDRESS, ERRORS, ERROR_ADAPTER, UNIT, normalize_error_handler, verify_error_handler


class ColosseumErrorABI(unittest.TestCase):
    def fixture(self):
        calls = '\n'.join(f'  call void @OSSetErrorHandler(i32 noundef {code}, ptr noundef %p) #5' for code in ERRORS)
        return f'''define dso_local void @fn_80006250() #0 {{
  %base = load i64, ptr @orre_guest_base, align 8
  %addr = add i64 %base, {CALLBACK_ADDRESS}
  %p = inttoptr i64 %addr to ptr
{calls}
  ret void
}}
define dso_local void @{CALLBACK}(i32 noundef %error, ptr noundef %context, ...) #0 {{
  ret void
}}
declare dso_local void @OSSetErrorHandler(i32 noundef, ptr noundef) #1
'''

    def test_fixed_call_and_dedicated_registry_entry(self):
        changed = normalize_error_handler(UNIT, self.fixture())
        self.assertNotIn('@OSSetErrorHandler', changed)
        self.assertEqual(changed.count('@' + ERROR_ADAPTER + '('), len(ERRORS) + 1)
        registry = registry_source({CALLBACK_ADDRESS: (CALLBACK, None)})
        self.assertIn(f'UINT32_C({CALLBACK_ADDRESS})', registry)
        self.assertIn(f'"{CALLBACK}", NULL, NULL', registry)

    def test_wrong_callback_or_call_site_is_rejected(self):
        fixture = self.fixture()
        for ir in (fixture.replace(str(CALLBACK_ADDRESS), str(CALLBACK_ADDRESS + 4)),
                   fixture.replace('%context, ...', '%context'),
                   fixture.replace('i32 noundef 16, ptr noundef %p', 'i32 noundef 7, ptr noundef %p'),
                   fixture.replace('fn_80006250', 'fn_80006254')):
            with self.subTest(ir=ir), self.assertRaises(ValueError):
                verify_error_handler(UNIT, ir)
        with self.assertRaises(ValueError):
            verify_error_handler('unrelated_unit', fixture)


if __name__ == '__main__':
    unittest.main()

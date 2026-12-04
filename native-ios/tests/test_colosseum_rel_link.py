"""GC6E01のREL接続が、照合したABIと呼出し数だけを使うことを確認する。"""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from colosseum_rel_link import verify_hook_abis


REQUIRE = 'void @orre_gc6e01_rel_require_resource(ptr, i32, i32, i32)'
RELEASE = 'i32 @orre_gc6e01_rel_release_resource(ptr, i32, i32)'
LOAD_CALL = '  call void @orre_gc6e01_rel_require_resource(ptr null, i32 16, i32 1, i32 2)\n'
RELEASE_CALL = '  %released = call i32 @orre_gc6e01_rel_release_resource(ptr null, i32 1, i32 2)\n'


class ColosseumRelLinkTests(unittest.TestCase):
    def test_exact_gc_hook_abi_and_sites(self):
        original = LOAD_CALL * 3 + RELEASE_CALL + f'declare {REQUIRE}\ndeclare {RELEASE}\n'
        provider = f'define {REQUIRE} {{\n}}\ndefine {RELEASE} {{\n}}\n'
        self.assertEqual(verify_hook_abis(original, provider), {
            'orre_gc6e01_rel_require_resource': 3, 'orre_gc6e01_rel_release_resource': 1,
        })
        for changed in (original.removeprefix(LOAD_CALL), original + RELEASE_CALL,
                        original.replace('i32 16', 'i64 16'),
                        original.replace('declare ' + RELEASE, 'define ' + RELEASE)):
            with self.subTest(changed=changed), self.assertRaises(ValueError):
                verify_hook_abis(changed, provider)
        with self.assertRaises(ValueError):
            verify_hook_abis(original, provider.replace(RELEASE, RELEASE.replace('i32 @', 'void @')))


if __name__ == '__main__':
    unittest.main(verbosity=2)

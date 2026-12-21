"""Exercise the GC6E01 entry instrumentation with synthetic LLVM IR."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from colosseum_boot_trace import MAIN_SITES, add_boot_trace


class ColosseumBootTraceTests(unittest.TestCase):
    def test_marks_entry_and_keeps_the_original_clear(self):
        source = '''define i32 @colo_game_main(i32 %count, ptr %args) {
entry:
  %buffer = call ptr @orre_gc6e01_clear_startup_block(ptr %args, i32 0, i32 6144)
  call void @prepare()
  ret i32 %count
}
define void @other() {
entry:
  call void @prepare()
  ret void
}
'''
        plan = {'colo_game_main': (
            ('orre_gc6e01_clear_startup_block', 1, '初期化'),
            ('prepare', 1, '準備'),
        )}
        result = add_boot_trace(source, plan)
        self.assertEqual(result.count('call void @orre_xd_startup_diagnostic('), 4)
        self.assertRegex(result, r'entry:\n  call void @orre_xd_startup_diagnostic.*\n'
                                 r'  call void @orre_xd_startup_diagnostic.*\n'
                                 r'  %buffer = call ptr @orre_gc6e01_clear_startup_block')
        self.assertIn(source[source.index('define void @other'):], result)
        self.assertIn('declare void @orre_xd_startup_diagnostic(ptr)', result)
        with self.assertRaisesRegex(ValueError, '重複'):
            add_boot_trace(result, plan)

    def test_reports_game_update_before_the_loop(self):
        source = '''define void @fn_800057B0() {
entry:
  call void @GSthreadCreate()
  br label %game
game:
  call void @GSgappUpdate()
  br label %game
}
'''
        sites = MAIN_SITES['fn_800057B0'][-1:]
        self.assertEqual(sites[0][0], 'GSthreadCreate')
        result = add_boot_trace(source, {'fn_800057B0': sites})
        outside, inside = result.split('\ngame:\n')
        self.assertIn('  call void @GSthreadCreate()\n  call void @orre_xd_startup_diagnostic(', outside)
        self.assertNotIn('call void @orre_xd_startup_diagnostic', inside)

    def test_checks_repeated_calls_and_keeps_the_other_branches(self):
        source = '''define void @boot(i1 %ready) {
entry:
  call void @protect(i32 0)
  call void @protect(i32 1)
  br i1 %ready, label %then, label %end
then:
  call void @setup()
  br label %end
end:
  ret void
}
'''
        plan = {'boot': (('protect', 2, '保護'), ('setup', 1, '登録'))}
        result = add_boot_trace(source, plan)
        self.assertEqual(result.count('call void @orre_xd_startup_diagnostic('), 2)
        self.assertIn('  call void @protect(i32 0)\n  call void @protect(i32 1)', result)
        self.assertIn('br i1 %ready, label %then, label %end', result)
        with self.assertRaisesRegex(ValueError, '順序または呼出し数'):
            add_boot_trace(source.replace('  call void @protect(i32 1)\n', ''), plan)
        with self.assertRaisesRegex(ValueError, '順序または呼出し数'):
            add_boot_trace(source, {'boot': tuple(reversed(plan['boot']))})


if __name__ == '__main__':
    unittest.main()

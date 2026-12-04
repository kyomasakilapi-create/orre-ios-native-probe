from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from colosseum_gx_fifo_init import adapt_fifo_init, ORIGINAL, OWNER, PROVIDER, UNIT


CALL = '  %fifo = call ptr @GXInit(ptr noundef %ring, i32 noundef %size)'
IR = f'''define void @{OWNER}(ptr %ring, i32 %size) {{
entry:
{CALL}
  ret void
}}
declare ptr @GXInit(ptr noundef, i32 noundef)
declare void @GXInitTexObj(ptr)
'''


class ColosseumGxFifoInitTests(unittest.TestCase):
    def test_checked_call(self):
        self.assertEqual(adapt_fifo_init(UNIT, IR), IR.replace(ORIGINAL + '(', PROVIDER + '('))
        self.assertEqual(adapt_fifo_init('other', 'declare void @GXInitTexObj(ptr)\n'),
                         'declare void @GXInitTexObj(ptr)\n')

    def test_rejects_other_gx_init_references(self):
        for unit, text in (('other', IR), (UNIT, IR.replace(OWNER, 'unrelated')),
                           (UNIT, IR.replace('i32 noundef %size', 'i64 noundef %size')),
                           (UNIT, IR.replace(CALL, '')), (UNIT, IR.replace(CALL, CALL + '\n' + CALL)),
                           (UNIT, IR + '@native = global ptr @GXInit\n')):
            with self.subTest(unit=unit, text=text), self.assertRaises(ValueError):
                adapt_fifo_init(unit, text)


if __name__ == '__main__':
    unittest.main()

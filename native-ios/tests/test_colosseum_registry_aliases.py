"""Check the Darwin argument ABI of fixed calls with old variadic declarations."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from colosseum_registry_aliases import plan


class RegistryAliases(unittest.TestCase):
    def test_fixes_the_declaration_and_all_direct_calls(self):
        provider = 'define zeroext i16 @sample(ptr %record, i32 %index) {'
        caller = ('declare zeroext i16 @sample__c42(...)\n'
                  '  %value = call zeroext i16 (ptr, i32) @sample__c42(ptr %record, i32 4)\n')
        rewrites, bindings, count = plan([('provider', provider), ('first', caller),
                                         ('second', caller.replace('(ptr, i32)', '(...)', 1))])
        self.assertEqual(count, 1)
        self.assertEqual(rewrites, {
            name: {0: 'declare zeroext i16 @sample__c42(ptr, i32)',
                   1: '  %value = call zeroext i16 @sample__c42(ptr %record, i32 4)'}
            for name in ('first', 'second')
        })
        self.assertIn('call zeroext i16 @sample(ptr %a0, i32 %a1)', bindings)

    def test_rejects_pointer_conversion_mixed_calls_and_ambiguous_definition(self):
        provider = 'define i32 @sample(ptr %record) {'
        declaration = 'declare i32 @sample__c42(...)\n'
        valid = '  %value = call i32 (...) @sample__c42(ptr %record)\n'
        for call in ('  %bad = call i32 (...) @sample__c42(i32 4)\n',
                     '  %bad = call i32 (...) @sample__c42(ptr %record, i32 4)\n',
                     '@dispatch = global ptr @sample__c42\n',
                     '@dispatch = global ptr @"sample__c42"\n',
                     '@prior = global ptr @other__c43\n'
                     '@dispatch = global [2 x ptr] [ptr @other__c43, ptr @sample__c42]\n'):
            with self.subTest(call=call):
                self.assertEqual(plan([('provider', provider), ('caller', declaration + valid + call)])[2], 0)
        self.assertEqual(plan([('a', provider), ('b', provider), ('caller', declaration + valid)])[2], 0)


if __name__ == '__main__':
    unittest.main()

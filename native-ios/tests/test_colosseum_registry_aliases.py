"""Check the Darwin argument ABI of fixed calls with old variadic declarations."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from colosseum_g1_aliases import abi, verify_pointer_uses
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

    def test_promoted_integer_abi_uses_each_signedness(self):
        provider = 'define signext i8 @sample(i16 zeroext %key, i32 %delta) {'
        caller = ('declare i32 @sample__c42(...)\n'
                  '  %value = call i32 (...) @sample__c42(i32 4, i8 signext -2)\n')
        inputs = [('provider', provider), ('caller', caller)]
        rewrites, bindings, count = plan(inputs)
        self.assertEqual(count, 1)
        self.assertEqual(rewrites['caller'][0], 'declare i32 @sample__c42(i32, i8 signext)')
        self.assertIn('trunc i32 %a0 to i16', bindings)
        self.assertIn('sext i8 %a1 to i32', bindings)
        self.assertIn('sext i8 %r to i32', bindings)
        self.assertEqual(plan([('provider', provider.replace('signext i8', 'i8')), ('caller', caller)])[2], 0)

    def test_fixed_declaration_is_adapted_only_for_a_verified_integer_difference(self):
        provider = 'define i32 @sample(i16 zeroext %key) {'
        caller = ('declare i32 @sample__c42(i32)\n'
                  '  %value = call i32 @sample__c42(i32 4)\n')
        rewrites, bindings, count = plan([('provider', provider), ('caller', caller)])
        self.assertEqual(count, 1)
        self.assertFalse(rewrites)
        self.assertIn('trunc i32 %a0 to i16', bindings)
        self.assertEqual(plan([('provider', provider.replace('i16 zeroext', 'i32')), ('caller', caller)])[2], 0)
        self.assertEqual(plan([('provider', provider), ('caller', caller.replace('i32)', 'ptr)'))])[2], 0)

    def test_void_caller_can_discard_an_actual_return_value(self):
        provider = 'define float @sample(i32 %key) {'
        caller = ('declare void @sample__c42(...)\n'
                  '  call void (i32) @sample__c42(i32 4)\n')
        rewrites, bindings, count = plan([('provider', provider), ('caller', caller)])
        self.assertEqual(count, 1)
        self.assertEqual(rewrites['caller'][0], 'declare void @sample__c42(i32)')
        self.assertIn('call float @sample(i32 %a0)\n  ret void', bindings)
        self.assertEqual(plan([('provider', provider.replace('float', 'void')),
                              ('caller', caller.replace('void', 'i32'))])[2], 0)

    def test_battle_table_address_stays_a_word_until_its_table_reader(self):
        name = 'fightKindDataBiosGetPtr__c2137'
        getter = f'  %record = call i32 @{name}(i32 noundef %kind)'
        source, target = abi('i32 i32'), abi('ptr zeroext-i16')
        reader = '  %flag = call i32 @fightKindDataBiosGetBossFlag__c2185(i32 noundef %record)'
        verify_pointer_uses(name, getter + '\n' + reader, getter, source, target)
        with self.assertRaisesRegex(ValueError, '未確認'):
            verify_pointer_uses(name, getter + '\n  %index = add i32 %record, 4', getter, source, target)


if __name__ == '__main__':
    unittest.main()

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from colosseum_gx_light import adapt_light_calls


class ColosseumGxLightTests(unittest.TestCase):
    def test_rewrites_the_original_color_word_to_the_guest_bridge(self):
        original = ('declare void @GXInitLightColor(ptr, i32)\n'
                    '  call void @GXInitLightColor(ptr %object, i32 287454020)\n')
        converted, names = adapt_light_calls('hsd_initialize', original)
        self.assertEqual(names, {'GXInitLightColor'})
        self.assertEqual(converted, original.replace('@GXInitLightColor(', '@orre_gc6e01_GXInitLightColor('))
        for unit, changed in (('foreign', original), ('hsd_initialize', original.replace('i32', 'i64')),
                              ('hsd_lobj', '@callback = global ptr @GXInitLightColor\n')):
            with self.subTest(unit=unit, source=changed), self.assertRaises(ValueError):
                adapt_light_calls(unit, changed)

"""GC6E01のGX行列の型とゲスト・ホストの経路を素材なしで検査する。"""
from pathlib import Path
import re
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from colosseum_gx_matrix_inputs import (
    INDIRECT, INDIRECT_READER, INPUT_ABI, NORMAL, POSITION, PROJECTION, SDK_ABI,
    adapt_matrix_imports, bridge_symbol, matrix_bridge_ir,
)


def fixture(argument, *names):
    declarations = '\n'.join(f'declare void @{name}({argument}, i32)' for name in names)
    calls = '\n'.join(f'  call void @{name}({argument} %matrix, i32 %index)' for name in names)
    return declarations + f'\ndefine void @sample({argument} %matrix, i32 %index) {{\n{calls}\n  ret void\n}}\n'


class ColosseumGxMatrixInputTests(unittest.TestCase):
    def test_int_address_and_both_pointer_origins_are_distinct(self):
        for unit, argument, names, suffix in (
            ('dolphin_thp_THPDraw', 'ptr', (POSITION, PROJECTION), ''),
            ('game_gs_gfx_layer_exact_800D7A70', 'i32', (POSITION, NORMAL), '_guest_address'),
            ('port_pbrfx', 'ptr', (POSITION,), '_native'),
        ):
            with self.subTest(unit=unit):
                source = fixture(argument, *names)
                updated = adapt_matrix_imports(unit, source)
                for name in names:
                    self.assertNotIn('@' + name + '(', updated)
                    self.assertIn(f'call void @{bridge_symbol(name, suffix)}({argument} %matrix', updated)
        unrelated = fixture('ptr', 'GXGetProjectionv')
        self.assertEqual(adapt_matrix_imports('unrelated', unrelated), unrelated)

    def test_unknown_origins_missing_calls_and_wrong_abi_are_rejected(self):
        source = fixture('ptr', POSITION)
        for unit, text in (
            ('unknown', source),
            ('port_pbrfx', fixture('ptr', NORMAL)),
            ('hsd_shadow', fixture('i32', POSITION)),
            ('hsd_shadow', source.replace(f'@{POSITION}(ptr %matrix, i32', f'@{POSITION}(ptr %matrix, i16')),
            ('hsd_shadow', source.replace(f'@{POSITION}', f'@"{POSITION}"')),
            ('hsd_shadow', f'declare void @{POSITION}(ptr, i32)\n@callback = external global ptr @{POSITION}\n'),
            ('hsd_shadow', ''),
        ):
            with self.subTest(unit=unit, fixture=text), self.assertRaises(ValueError):
                adapt_matrix_imports(unit, text)

    def test_native_and_guest_bridge_use_different_paths(self):
        def params(signature):
            return ', '.join(f'{arg.argument()} %p{i}' for i, arg in enumerate(signature.arguments))

        renderer = '\n'.join(f'define void @{name}({params(signature)}) {{\n  ret void\n}}'
                             for name, signature in SDK_ABI.items())
        shared = '\n'.join(
            f'{SDK_ABI[name].declaration(name)}\n'
            f'define void @{INDIRECT_READER if name == INDIRECT else "orre_xd_" + name}({params(signature)}) {{\n'
            f'  call void @{name}({params(SDK_ABI[name])})\n  ret void\n}}'
            for name, signature in INPUT_ABI.items()
        ) + '\ndeclare void @orre_xd_report_renderer_fatal(ptr, ptr)\n'
        adapted = matrix_bridge_ir(shared, renderer)
        native = re.search(r'define void @' + bridge_symbol(POSITION, '_native') + r'\([^\n]+\n([^}]+)', adapted)[1]
        self.assertIn(f'call void @{POSITION}(ptr %pointer, i32 %index)', native)
        self.assertNotIn(bridge_symbol(POSITION), native)
        for name in (POSITION, NORMAL):
            guest = re.search(r'define void @' + bridge_symbol(name, '_guest_address') + r'\([^\n]+\n([^}]+)', adapted)[1]
            self.assertIn('inttoptr i32 %address to ptr', guest)
            self.assertIn(f'call void @{bridge_symbol(name)}(ptr %pointer, i32 %index)', guest)
        self.assertNotIn('@orre_xd_report_renderer_fatal(', adapted)
        self.assertIn('call void @orre_xd_startup_diagnostic(ptr %message)', adapted)
        with self.assertRaises(ValueError):
            matrix_bridge_ir(shared, renderer.replace('ptr %p', 'i32 %p'))


if __name__ == '__main__':
    unittest.main(verbosity=2)

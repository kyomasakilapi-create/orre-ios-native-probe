"""GC6E01のGXスカラー転送先と生成するオブジェクトを確認する。"""
import hashlib
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from colosseum_gx_state import STATE_TYPES, VOID, build_gx_state_providers
from symbol_bindings import Signature, binding_ir, parse_signature


def fixture_units(work):
    groups = {
        'native_gamma': [('GXSetDispCopyGamma', STATE_TYPES['GXSetDispCopyGamma'][0])],
        'native_other': [('GXSetAlphaUpdate', STATE_TYPES['GXSetAlphaUpdate'][0])],
        'legacy': [(name, args) for name, (_, args) in STATE_TYPES.items()],
    }
    units = {}
    for unit, items in groups.items():
        path = work / (unit + '.ll')
        data = '\n'.join(Signature(VOID, args).declaration(name) for name, args in items).encode()
        path.write_bytes(data)
        units[unit] = (path, hashlib.sha256(data).hexdigest())
    return units


def fixture_provider(native, port, work, clang, headers, cxx_headers, sources):
    source, = sources
    text = []
    for name, (args, _) in STATE_TYPES.items():
        if name == 'GXSetDispCopyGamma':
            name = 'orre_sms_GXSetDispCopyGamma'
        signature = Signature(VOID, args)
        text.append(binding_ir(name, signature, 'unused_fixture_target', signature))
    ir = work / 'gx_api.ll'
    ir.write_text('\n'.join(text), encoding='utf-8')
    return [(source, ir)]


class ColosseumGxStateTests(unittest.TestCase):
    @patch('colosseum_gx_state.compile_abi_sources', side_effect=fixture_provider)
    @patch('colosseum_gx_state.subprocess.run')
    def test_archive_uses_checked_raw_exports_without_isolated_renderer(self, run, compile_abi):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            units = fixture_units(root)
            changed, objects, summary = build_gx_state_providers(
                units, root, root, root, ['clang'], root, root, renderer_archive=True)
            bridge, = objects
            self.assertEqual(bridge.name, 'legacy-widths.o')
            self.assertEqual(set(changed), {'native_gamma', 'legacy'})
            self.assertIn('declare void @orre_sms_GXSetDispCopyGamma(i32)',
                          changed['native_gamma'].with_suffix('.ll').read_text())
            text = bridge.with_suffix('.ll').read_text()
            calls = dict(parse_signature(line) for line in text.splitlines() if line.startswith('  call '))
            expected = {name if name != 'GXSetDispCopyGamma' else 'orre_sms_GXSetDispCopyGamma': Signature(VOID, args)
                        for name, (args, _) in STATE_TYPES.items()}
            self.assertEqual(calls, expected)
            self.assertEqual(summary['renderer_archive_imports'], sorted(expected))
            self.assertIn('trunc i32 %a0 to i8', text)
            self.assertIn('zext i8 %a0 to i32', text)
            self.assertFalse((bridge.parent / 'gx-state.ll').exists())
            self.assertEqual({call.args[0][-1] for call in run.call_args_list}, {*changed.values(), bridge})
            compile_abi.assert_called_once()

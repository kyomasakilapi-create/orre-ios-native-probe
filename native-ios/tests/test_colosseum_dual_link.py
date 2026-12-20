"""Check the two-title link plan with synthetic ARM64 symbol tables."""
import json
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

from test_colosseum_symbol_namespace import write_object
from colosseum_symbol_namespace import N_WEAK_DEF, ObjectSymbols
from dual_retail_link import SHARED, link_inputs


class DualRetailLink(unittest.TestCase):
    def make_inputs(self, root):
        xd, gc6 = root / 'xd', root / 'gc6'
        runtime = xd / 'build/native-ios-runtime-fifo'
        (runtime / 'objects').mkdir(parents=True)
        gc6_link = gc6 / 'build/strict'
        gc6_link.mkdir(parents=True)
        (gc6 / 'reports').mkdir()
        stage = {'exit_code': 0, 'undefined_count': 0, 'duplicate_count': 0,
                 'dol_entries': 2256, 'namespaced_guest_symbols': 4}
        (gc6 / 'reports/gc6e01-apple-sdk-link.json').write_text(json.dumps({
            'disc_id': 'GC6E01', 'linker': 'Apple ld', 'source_units': 1633, 'rom_input': False,
            'source_commit': 'abcd', 'retail_entry_with_image': stage,
            'boot_title_with_retained_registry': {'with_extra_image': True},
        }), encoding='utf-8')
        renderer = str(root / 'shared renderer/libsms_gx.a')
        xd_args = ['-force_load', str(runtime / 'libOrreRuntime.a'), '-force_load', renderer,
                   '-framework', 'Metal']
        gc6_args = ['-e', '_orre_gc6e01_retail_enter', '-force_load', renderer,
                    '-framework', 'Metal', '-framework', 'AudioToolbox']
        shared_names = [f'_host{index}'.encode() for index in range(len(SHARED))]
        pairs = []
        for (source, runtime_name), name in zip(SHARED.items(), shared_names, strict=True):
            isolated = gc6_link / f'{name.decode()}.o'
            write_object(isolated, [(name, 0x0F, 24)])
            write_object(runtime / 'objects' / runtime_name, [(name, 0x0F, 24)])
            pairs.append([str(gc6_link / source), str(isolated)])
        guest = gc6_link / 'guest.o'
        table = gc6_link / 'table.o'
        write_object(runtime / 'objects/xd.o', [(b'_game_function', 0x0F, 72)])
        write_object(guest, [(b'_game_function', 0x0F, 72), (b'_orre_gc6e01_retail_enter', 0x0F, 24),
                             (b'_orre_gc6_native_colo_game_main', 0x0F, 48), (shared_names[0], 0x01, 0)])
        write_object(table, [(b'_game_function', 0x01, 0)])
        # The DVD provider directory also contains rewritten guest callers.
        pairs.append([str(gc6_link / 'dvd-providers/game_dvd_caller.o'), str(guest)])
        pairs.append([str(table), str(table)])
        (gc6_link / 'retail-entry-with-image.objects.json').write_text(json.dumps(pairs), encoding='utf-8')
        (gc6_link / 'retail-entry-with-image.rsp').write_text(
            '\n'.join(map(json.dumps, [*gc6_args, *(row[1] for row in pairs)])), encoding='utf-8')
        return xd_args, xd, gc6

    def test_combined_link_keeps_shared_host_and_retargets_registry(self):
        with tempfile.TemporaryDirectory() as directory, patch.dict(os.environ, {'GITHUB_SHA': 'abcd'}):
            root = Path(directory)
            source = self.make_inputs(root)
            flags, summary = link_inputs(*source, root / 'isolated')
            self.assertEqual(flags[0], '-dead_strip')
            self.assertEqual(flags[3:], ['-framework', 'AudioToolbox'])
            self.assertEqual(summary['共有ランタイム提供元'], len(SHARED))
            self.assertEqual(summary['共有Metalアーカイブ'], 1)
            guest, table = [ObjectSymbols(Path(arg).read_bytes()) for arg in flags[1:3]]
            self.assertIn(b'_orre_gc6_native_game_function', guest.definitions())
            self.assertEqual({name for _, name, _, _ in table.external()}, {b'_orre_gc6_native_game_function'})
            self.assertIn(b'_host0', {name for _, name, _, _ in guest.external()})

    def test_compiler_weak_helper_can_be_dropped_only_without_a_caller(self):
        with tempfile.TemporaryDirectory() as directory, patch.dict(os.environ, {'GITHUB_SHA': 'abcd'}):
            root = Path(directory)
            args, xd, gc6 = self.make_inputs(root)
            write_object(gc6 / 'build/strict/_host0.o', [(b'_host0', 0x0F, 24),
                                                         (b'_cxx_inline', 0x1F, 48, N_WEAK_DEF)])
            link_inputs(args, xd, gc6, root / 'isolated')
            write_object(gc6 / 'build/strict/table.o', [(b'_game_function', 0x01, 0), (b'_cxx_inline', 0x01, 0)])
            with self.assertRaisesRegex(ValueError, '未提供の弱い外部参照'):
                link_inputs(args, xd, gc6, root / 'isolated')

    def test_rejects_missing_shared_symbols(self):
        with tempfile.TemporaryDirectory() as directory, patch.dict(os.environ, {'GITHUB_SHA': 'abcd'}):
            root = Path(directory)
            args, xd, gc6 = self.make_inputs(root)
            write_object(xd / 'build/native-ios-runtime-fifo/objects/core_guest_window.o', [])
            with self.assertRaisesRegex(ValueError, '共有実装の外部定義が不足'):
                link_inputs(args, xd, gc6, root / 'isolated')


if __name__ == '__main__':
    unittest.main()

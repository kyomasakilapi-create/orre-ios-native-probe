"""Apple ldの標準診断とツール設定の失敗を、SDK不要の合成ログで確認する。"""
from pathlib import Path
import json
import sys
from tempfile import TemporaryDirectory
import unittest
from unittest.mock import patch


sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from colosseum_apple_sdk import metal_archive, parse_apple_diagnostics, sdk_link_options


class AppleLinkDiagnostics(unittest.TestCase):
    def test_undefined_and_references_from_the_entry(self):
        result = parse_apple_diagnostics('''Undefined symbols for architecture arm64:
  "_first", referenced from:
      _colo_game_main in game_main.o
      _draw in video.o
  "_second", referenced from:
      _draw in video.o
ld: symbol(s) not found for architecture arm64
''', 1)
        self.assertEqual(result['undefined_symbols'], ['_first', '_second'])
        self.assertEqual(result['undefined_count'], 2)
        self.assertEqual(result['direct_entry_dependencies'], ['_first'])

    def test_duplicate_definitions(self):
        result = parse_apple_diagnostics('''duplicate symbol '_example' in:
    first.o
    second.o
ld: 1 duplicate symbols
''', 1)
        self.assertEqual(result['duplicate_symbols'], ['_example'])
        self.assertEqual(result['duplicate_count'], 1)
        self.assertEqual(result['undefined_count'], 0)

    def test_success_and_unexpected_link_failures(self):
        self.assertEqual(parse_apple_diagnostics('', 0)['undefined_count'], 0)
        with self.assertRaises(RuntimeError):
            parse_apple_diagnostics('ld: library not found for -lSystem', 1)
        with self.assertRaises(RuntimeError):
            parse_apple_diagnostics('ld: warning: ignoring file input.o for architecture arm64', 0)
        with self.assertRaises(RuntimeError):
            parse_apple_diagnostics('ld: symbol(s) not found for architecture arm64', 1)

    def test_requires_selected_device_sdk_and_links_system(self):
        with TemporaryDirectory() as directory:
            sdk = Path(directory) / 'iPhoneOS.sdk'
            lib = sdk / 'usr/lib'
            lib.mkdir(parents=True)
            (lib / 'libSystem.tbd').touch()
            with patch('colosseum_apple_sdk.subprocess.check_output', side_effect=[str(sdk), '18.6']):
                version, options = sdk_link_options(sdk)
            self.assertEqual(version, '18.6')
            self.assertEqual(options, ['-syslibroot', str(sdk.resolve()), '-lSystem', '-no_adhoc_codesign'])
            with patch('colosseum_apple_sdk.subprocess.check_output', return_value=str(sdk)):
                with self.assertRaises(ValueError):
                    sdk_link_options(Path(directory) / 'iPhoneSimulator.sdk')

    def test_metal_archive_requires_local_renderer_and_shader_libraries(self):
        with TemporaryDirectory() as directory:
            root = Path(directory) / 'renderer-build'
            shaders = root / '_vkdeps/glslang-build'
            shaders.mkdir(parents=True)
            archive = root / 'libsms_gx.a'
            archive.touch()
            manifest = root / 'renderer-targets.json'
            manifest.write_text(json.dumps({'library': str(archive)}), encoding='utf-8')
            names = ('libglslang.a', 'libSPIRV.a', 'libglslang-default-resource-limits.a')
            with self.assertRaises(ValueError):
                metal_archive(root)
            for name in names:
                (shaders / name).touch()
            self.assertEqual(metal_archive(root), (archive.resolve(), sorted(shaders.resolve() / n for n in names)))
            foreign_archive = Path(directory) / archive.name
            foreign_archive.touch()
            manifest.write_text(json.dumps({'library': str(foreign_archive)}), encoding='utf-8')
            with self.assertRaises(ValueError):
                metal_archive(root)


if __name__ == '__main__':
    unittest.main()

"""固定版に対する音量の合成試験。公開ソースの取得済み作業先だけを使用する。"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from native_test_support import native_tools

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from colosseum_audio_volume import build_volume_ir, check_volume_calls, check_volume_provider
from xd_static_tools import compiler_include


class ColosseumVolumeTests(unittest.TestCase):
    def test_provider_and_caller_abi_are_exact(self):
        ir = ('define i32 @colo_volume_master() { ret i32 0 }\n'
              'define i32 @colo_volume_group(i32 %music) { ret i32 0 }\n'
              'declare ptr @getenv(ptr)\n')
        check_volume_provider(ir)
        for extra in ('define i32 @foreign() { ret i32 0 }\n',
                      'declare void @foreign(ptr)\n', '@foreign = global i32 0\n'):
            with self.subTest(extra=extra), self.assertRaises(ValueError):
                check_volume_provider(ir + extra)
        with self.assertRaises(ValueError):
            check_volume_provider(ir.replace('i32 %music', 'ptr %music'))
        call = '%out = call i32 @colo_volume_group(i32 1)'
        check_volume_calls(call, {'colo_volume_group': 1})
        for wrong in (call.replace('i32 1', 'ptr null'), call + '\n' + call,
                      '@pointer = global ptr @colo_volume_group'):
            with self.subTest(wrong=wrong), self.assertRaises(ValueError):
                check_volume_calls(wrong, {'colo_volume_group': 1})

    @unittest.skipUnless(os.getenv('ORRE_COLOSSEUM_PORT'), '固定版の公開ソースが必要')
    def test_default_clamping_and_group_choice(self):
        port = Path(os.environ['ORRE_COLOSSEUM_PORT']).resolve()
        clang, cc, clang_flags, cc_flags, env, extension = native_tools()
        compiler = [str(clang), '--no-default-config', *clang_flags, '-O2']
        cases = (
            ({}, '256 256 256 256', ()),
            ({'COLO_MUSIC_VOLUME': ''}, '256 256 256 256', ()),
            ({'COLO_VOLUME': '-10', 'COLO_MUSIC_VOLUME': '130', 'COLO_SFX_VOLUME': '25'},
             '0 64 256 256', ('COLO_VOLUME 0', 'COLO_SFX_VOLUME 25')),
            ({'COLO_VOLUME': '51', 'COLO_MUSIC_VOLUME': '33', 'COLO_SFX_VOLUME': '8'},
             '130 20 84 84', ('COLO_VOLUME 51', 'COLO_MUSIC_VOLUME 33', 'COLO_SFX_VOLUME 8')),
        )
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            ir = build_volume_ir(port, root / 'volume.ll', compiler,
                                 ['-isystem', str(compiler_include([str(clang)]))])
            obj = ir.with_suffix('.o')
            subprocess.run([*compiler, '-c', ir, '-o', obj], check=True, env=env)
            fixture = root / 'volume_probe.c'
            fixture.write_text('''#include <stdarg.h>
#include <stdio.h>
int colo_volume_master(void);
int colo_volume_group(int music);
void colo_log(const char *format, ...) {
    va_list arguments;
    va_start(arguments, format);
    vfprintf(stderr, format, arguments);
    va_end(arguments);
}
int main(void) {
    printf("%d %d %d %d\\n", colo_volume_master(), colo_volume_group(0),
           colo_volume_group(1), colo_volume_group(-7));
    return 0;
}
''', encoding='utf-8')
            probe = root / ('volume-probe' + extension)
            subprocess.run([str(cc), *cc_flags, str(fixture), str(obj), '-o', str(probe)], check=True, env=env)
            clean = {key: value for key, value in env.items()
                     if key not in {'COLO_VOLUME', 'COLO_MUSIC_VOLUME', 'COLO_SFX_VOLUME'}}
            for settings, expected, logs in cases:
                with self.subTest(settings=settings):
                    result = subprocess.run([str(probe)], env={**clean, **settings},
                                            capture_output=True, text=True, check=True)
                    self.assertEqual(result.stdout.strip(), expected)
                    self.assertEqual(result.stderr.splitlines(), ['settings: ' + line for line in logs])


if __name__ == '__main__':
    unittest.main(verbosity=2)

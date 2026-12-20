"""固定版GC6E01のメッセージキュー初期化に使う合成データ。"""
import hashlib
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from colosseum_message_queue import message_queue_impl, verify_queue_calls
from native_test_support import native_tools


IR = '''declare dso_local void @OSInitMessageQueue(ptr noundef, ptr noundef, i32 noundef) #1
  call void @OSInitMessageQueue(ptr noundef %queue, ptr noundef %messages, i32 noundef 1) #2
'''
GBA_UNIT = 'game_menu_menu_exact_8007B350'
HOST_FIXTURE = b'''void OSInitThreadQueue(gptr q) { wr32(q, 0); wr32(q + 4, 0); }
void OSInitMessageQueue(gptr mq, gptr msgArray, s32 count)
{
    for (u32 offset = 0; offset < 16; offset += 8) OSInitThreadQueue(mq + offset);
    const u32 fields[] = {msgArray, count, 0, 0};
    for (u32 i = 0; i < 4; ++i) wr32(mq + 16 + 4 * i, fields[i]);
}
'''


class ColosseumMessageQueueTests(unittest.TestCase):
    def test_validates_fixed_abi_and_capacity(self):
        verify_queue_calls(GBA_UNIT, IR)
        for unit, contents in (('unexpected', IR), (GBA_UNIT, IR.replace('i32 noundef 1', 'i32 noundef 2')),
                               (GBA_UNIT, IR.replace('ptr noundef %queue', 'i32 noundef 100')),
                               (GBA_UNIT, IR + '@callback = global ptr @OSInitMessageQueue\n')):
            with self.subTest(unit=unit, contents=contents), self.assertRaisesRegex(ValueError, 'メッセージキュー'):
                verify_queue_calls(unit, contents)

    def test_guest_queue_fields_and_bounds(self):
        tests = Path(__file__).resolve().parent
        core = tests.parent / 'core'
        _, cc, _, flags, env, extension = native_tools()
        with tempfile.TemporaryDirectory() as directory:
            work = Path(directory)
            source = work / 'os.c'
            source.write_bytes(HOST_FIXTURE)
            include = work / 'colosseum_message_queue_pinned.inc'
            with self.assertRaisesRegex(ValueError, 'SHA256'):
                message_queue_impl(source, include)
            with patch('colosseum_message_queue.OS_SOURCE_SHA256', hashlib.sha256(HOST_FIXTURE).hexdigest()):
                message_queue_impl(source, include)
            executable = work / ('message-queue-test' + extension)
            sources = ['colosseum_message_queue', 'runtime_core', 'guest_window', 'guest_access']
            subprocess.run([str(cc), *flags, '-std=c11', '-Wall', '-Wextra', '-Werror', '-DORRE_RUNTIME_BUILD',
                            '-I', str(core), '-I', str(work), str(tests / 'colosseum_message_queue_test.c'),
                            *(str(core / (name + '.c')) for name in sources), '-o', str(executable)], check=True, env=env)
            subprocess.run([str(executable)], check=True, env=env)
            for invalid in ('unaligned', 'short-buffer', 'zero-capacity', 'invalid-state'):
                with self.subTest(invalid=invalid):
                    self.assertEqual(subprocess.run([str(executable), invalid], env=env).returncode, 42)

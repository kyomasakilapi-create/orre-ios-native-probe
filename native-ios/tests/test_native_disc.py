"""iPhoneと共有するC読み取り器を、合成ISO/RVZとPython参照実装で比較する。"""
import ctypes as c
import hashlib
import io
import os
from pathlib import Path
import random
import struct
import unittest

from test_disc_reference import image, rvz, rehash, put32, DiscReader, DiscError, prng

READ = c.CFUNCTYPE(c.c_int, c.c_void_p, c.c_uint64, c.c_void_p, c.c_size_t)


class Layout(c.Structure):
    _fields_ = [('game_id', c.c_char * 7), ('rvz', c.c_int)]
    _fields_ += [(name, c.c_uint32) for name in ['codec', 'chunk_size', 'dol_entry', 'code_sections',
                                               'data_sections', 'fst_entries', 'file_count', 'bss_size']]
    _fields_ += [(name, c.c_uint64) for name in ['physical_size', 'logical_size', 'dol_bytes_read']]


class NativeReader:
    library = None

    def __init__(self, data):
        self.handle = None
        data = bytes(data)
        self.data = data
        def read(context, offset, target, size):
            if offset > len(data) or size > len(data) - offset:
                return 0
            c.memmove(target, data[offset:offset + size], size)
            return 1
        self.callback = READ(read)
        error = c.create_string_buffer(512)
        self.handle = self.library.orre_disc_reader_open(self.callback, None, len(data), error, len(error))
        if not self.handle:
            raise DiscError(error.value.decode('utf-8'))

    def close(self):
        if self.handle:
            self.library.orre_disc_reader_close(self.handle)
            self.handle = None

    def __enter__(self): return self
    def __exit__(self, *args): self.close()

    def read(self, offset, size):
        result = c.create_string_buffer(max(1, size))
        if not self.library.orre_disc_reader_read(self.handle, offset, result, size):
            raise DiscError(self.library.orre_disc_reader_error(self.handle).decode('utf-8'))
        return result.raw[:size]

    def inspect(self):
        layout = Layout()
        if not self.library.orre_disc_reader_inspect(self.handle, c.byref(layout)):
            raise DiscError(self.library.orre_disc_reader_error(self.handle).decode('utf-8'))
        return layout


def configure(path):
    if os.name == 'nt':
        # 取得済みMSYS2ランタイムのパス。呼出側が指定し、認証情報は読まない。
        if os.environ.get('ORRE_MINGW_BIN'):
            NativeReader.dll_directory = os.add_dll_directory(os.environ['ORRE_MINGW_BIN'])
    lib = c.CDLL(str(Path(path).resolve()))
    lib.orre_disc_reader_open.argtypes = [READ, c.c_void_p, c.c_uint64, c.c_char_p, c.c_size_t]
    lib.orre_disc_reader_open.restype = c.c_void_p
    lib.orre_disc_reader_close.argtypes = [c.c_void_p]
    lib.orre_disc_reader_read.argtypes = [c.c_void_p, c.c_uint64, c.c_void_p, c.c_size_t]
    lib.orre_disc_reader_error.argtypes = [c.c_void_p]
    lib.orre_disc_reader_error.restype = c.c_char_p
    lib.orre_disc_reader_inspect.argtypes = [c.c_void_p, c.POINTER(Layout)]
    lib.orre_disc_reader_self_test.argtypes = [c.c_char_p, c.c_size_t]
    NativeReader.library = lib


class NativeDiscTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        configure(os.environ['ORRE_DISC_LIBRARY'])

    def test_self_test(self):
        text = c.create_string_buffer(512)
        self.assertEqual(NativeReader.library.orre_disc_reader_self_test(text, len(text)), 1, text.value)
        self.assertIn('8項目成功', text.value.decode('utf-8'))

    def compare(self, compressed):
        reference = DiscReader(io.BytesIO(compressed))
        with NativeReader(compressed) as reader:
            layout, expected = reader.inspect(), reference.inspect_layout()
            self.assertEqual(layout.game_id.decode('ascii'), expected['ゲームID'])
            self.assertEqual(layout.file_count, 2)
            self.assertEqual(layout.dol_entry, 0x80003100)
            self.assertEqual(layout.dol_bytes_read, 32)
            self.assertEqual(layout.bss_size, 16)
            rng = random.Random(422)
            requests = [(0, 0x80), (0x78, 32), (0x7ffc, 8), (0x10000, 0x180), (0x20000, 0)]
            requests += [(at, min(5111, reference.logical_size - at)) for at in [rng.randrange(reference.logical_size) for _ in range(30)]]
            for at, size in requests:
                self.assertEqual(reader.read(at, size), reference.read(at, size), (at, size))

    def test_iso(self): self.compare(image())
    def test_rvz_none(self): self.compare(rvz(image(), 0))
    def test_rvz_zstd(self): self.compare(rvz(image(), 5))
    def test_rvz_mixed_packed(self): self.compare(rvz(image(), 5, literal_pack=True, mixed=True))

    def test_rvz_random_padding(self):
        data = bytearray(image())
        seed = struct.pack('>17I', *range(17))
        data[0x10000:0x18000] = prng(seed, 0x8000, 0x10000)
        packed = struct.pack('>I', 0x80008000) + seed
        compressed = rvz(data, 5, packed_blocks={2: packed})
        with NativeReader(compressed) as reader:
            self.assertEqual(reader.read(0xfff1, 0x8010), bytes(data[0xfff1:0x18001]))

    def test_rvz_header_hash(self):
        data = bytearray(rvz(image()))
        data[0x70] ^= 1
        with self.assertRaisesRegex(DiscError, 'SHA-1'):
            NativeReader(data)

    def test_rvz_truncated(self):
        with self.assertRaises(DiscError): NativeReader(rvz(image())[:-1])

    def test_rvz_bad_group_range(self):
        data = bytearray(rvz(image(), 0))
        group = struct.unpack_from('>Q', data, 0x48 + 0xc8)[0]
        put32(data, group, len(data))
        with self.assertRaisesRegex(DiscError, '物理範囲'):
            NativeReader(data)

    def test_rvz_bad_chunk(self):
        data = bytearray(rvz(image()))
        put32(data, 0x48 + 0xc, 0x9000)
        rehash(data)
        with self.assertRaisesRegex(DiscError, 'チャンク'):
            NativeReader(data)

    def test_unsupported_codec_message(self):
        with self.assertRaisesRegex(DiscError, '圧縮方式2.*未対応'):
            NativeReader(rvz(image(), 2))

    def test_read_bounds(self):
        with NativeReader(rvz(image())) as reader:
            for at, size in [(-1, 4), (len(image()), 1), (len(image()) + 1, 0)]:
                with self.subTest(at=at), self.assertRaises(DiscError): reader.read(at, size)
            self.assertEqual(reader.read(0x5000, 8), b'example!')

    def test_bad_fst_name(self):
        data = bytearray(image())
        end = 0x3000 + struct.unpack_from('>I', data, 0x428)[0]
        data[0x3000 + 48:end] = b'x' * (end - 0x3000 - 48)
        with NativeReader(data) as reader, self.assertRaisesRegex(DiscError, '名前'):
            reader.inspect()

    def test_japanese_fst_name(self):
        data = bytearray(image())
        # ソ = 0x83 0x5c。後続バイトの0x5cをパス区切りと扱わない。
        data[0x3000 + 48:0x3000 + 51] = b'\x83\x5c\0'
        with NativeReader(data) as reader:
            self.assertEqual(reader.inspect().file_count, 2)

    def test_dol_bounds(self):
        data = bytearray(image())
        put32(data, 0x1048, 0x817ffff0)
        with NativeReader(data) as reader, self.assertRaisesRegex(DiscError, 'MEM1'):
            reader.inspect()

    def test_partial_last_chunk(self):
        data = image()[:0x18679]
        with NativeReader(rvz(data)) as reader:
            self.assertEqual(reader.read(0x7fff, len(data) - 0x7fff), data[0x7fff:])
            self.assertEqual(reader.inspect().file_count, 2)

    def test_fst_parent_bounds(self):
        data = bytearray(image())
        put32(data, 0x3000 + 12 + 4, 1)
        with NativeReader(data) as reader, self.assertRaisesRegex(DiscError, '親子関係'):
            reader.inspect()

    def test_fst_file_bounds(self):
        data = bytearray(image())
        put32(data, 0x3000 + 24 + 8, 0xffffffff)
        with NativeReader(data) as reader, self.assertRaisesRegex(DiscError, 'FSTファイル'):
            reader.inspect()

    def test_failed_io(self):
        callback = READ(lambda *args: 0)
        error = c.create_string_buffer(512)
        handle = NativeReader.library.orre_disc_reader_open(callback, None, 0x20000, error, len(error))
        self.assertFalse(handle)
        self.assertIn('読み取れません', error.value.decode('utf-8'))


if __name__ == '__main__':
    unittest.main(verbosity=2)

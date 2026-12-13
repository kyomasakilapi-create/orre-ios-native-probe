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


class Boot(c.Structure):
    _fields_ = [('entry', c.c_uint32), ('arena_low', c.c_uint32), ('arena_high', c.c_uint32), ('loaded_bytes', c.c_uint64)]


class DolRegion(c.Structure):
    _fields_ = [('address', c.c_uint32), ('size', c.c_uint32)]


class DolMap(c.Structure):
    _fields_ = [('regions', DolRegion * 19), ('count', c.c_size_t)]


class Revision(c.Structure):
    _fields_ = [('game_id', c.c_char * 7), ('disc_number', c.c_uint8), ('revision', c.c_uint8),
                ('dol_sha1', c.c_uint8 * 20), ('dol_size', c.c_uint64)]


class File(c.Structure):
    _fields_ = [('entry', c.c_uint32), ('offset', c.c_uint32), ('size', c.c_uint32), ('directory', c.c_int)]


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

    def revision(self):
        revision = Revision()
        if not self.library.orre_disc_reader_revision(self.handle, c.byref(revision)):
            raise DiscError(self.library.orre_disc_reader_error(self.handle).decode('utf-8'))
        return revision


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
    lib.orre_disc_bytes_match_sha1.argtypes = [c.c_void_p, c.c_size_t, c.c_void_p]
    lib.orre_disc_reader_inspect.argtypes = [c.c_void_p, c.POINTER(Layout)]
    lib.orre_disc_reader_self_test.argtypes = [c.c_char_p, c.c_size_t]
    lib.orre_disc_reader_load_mem1.argtypes = [c.c_void_p, c.c_void_p, c.c_size_t, c.POINTER(Boot)]
    lib.orre_disc_reader_load_mem1_with_map.argtypes = [c.c_void_p, c.c_void_p, c.c_size_t, c.POINTER(Boot),
                                                     c.POINTER(DolMap)]
    lib.orre_disc_reader_revision.argtypes = [c.c_void_p, c.POINTER(Revision)]
    lib.orre_disc_revision_is_pinned_xd.argtypes = [c.POINTER(Revision)]
    lib.orre_disc_revision_is_pinned_colosseum.argtypes = [c.POINTER(Revision)]
    lib.orre_disc_reader_find.argtypes = [c.c_void_p, c.c_char_p, c.POINTER(File)]
    lib.orre_disc_reader_entry.argtypes = [c.c_void_p, c.c_uint32, c.POINTER(File)]
    lib.orre_disc_reader_read_file.argtypes = [c.c_void_p, c.c_uint32, c.c_uint64, c.c_void_p, c.c_size_t]
    NativeReader.library = lib


class NativeDiscTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        configure(os.environ['ORRE_DISC_LIBRARY'])

    def test_self_test(self):
        text = c.create_string_buffer(512)
        self.assertEqual(NativeReader.library.orre_disc_reader_self_test(text, len(text)), 1, text.value)
        self.assertIn('8項目成功', text.value.decode('utf-8'))

    def test_pinned_fingerprint_requires_all_staged_bytes(self):
        payload = b'example!\0'
        expected = hashlib.sha1(payload).digest()
        check = NativeReader.library.orre_disc_bytes_match_sha1
        self.assertTrue(check(payload, len(payload), expected))
        self.assertFalse(check(payload, len(payload) - 1, expected))
        self.assertFalse(check(b'example!\1', len(payload), expected))
        self.assertFalse(check(payload, 32 * 1024 * 1024 + 1, expected))
        self.assertFalse(check(None, len(payload), expected))
        self.assertFalse(check(payload, len(payload), None))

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

    def test_load_mem1_iso(self):
        data = bytearray(image())
        data[0x1100:0x1120] = bytes(range(32))
        with NativeReader(data) as reader:
            memory, boot = c.create_string_buffer(0x1800000), Boot()
            c.memset(memory, 0xa5, len(memory))
            self.assertEqual(reader.library.orre_disc_reader_load_mem1(reader.handle, memory, len(memory), c.byref(boot)), 1)
            self.assertEqual(memory.raw[0x3100:0x3120], bytes(range(32)))
            self.assertEqual(memory.raw[:6], b'GXXE01')
            self.assertEqual(struct.unpack_from('>I', memory.raw, 0x20)[0], 0x0d15ea5e)
            self.assertEqual(boot.entry, 0x80003100)
            self.assertEqual(boot.arena_low, 0x80004020)
            self.assertEqual(boot.arena_high, 0x81700000)
            self.assertEqual(boot.loaded_bytes, 32)
            self.assertEqual(memory.raw[-16:], bytes(16))

    def test_load_mem1_rvz(self):
        data = bytearray(image())
        data[0x1100:0x1120] = bytes(range(32))
        with NativeReader(rvz(data)) as reader:
            memory, boot = c.create_string_buffer(0x1800000), Boot()
            self.assertEqual(reader.library.orre_disc_reader_load_mem1(reader.handle, memory, len(memory), c.byref(boot)), 1)
            self.assertEqual(memory.raw[0x3100:0x3120], bytes(range(32)))

    def test_bss_preserves_initialized_data(self):
        data = bytearray(image())
        put32(data, 0x101c, 0x200)
        put32(data, 0x1064, 0x80004000)
        put32(data, 0x10ac, 16)
        put32(data, 0x10d8, 0x80003ff0)
        put32(data, 0x10dc, 0x40)
        data[0x1200:0x1210] = b'data' * 4
        with NativeReader(rvz(data)) as reader:
            memory, boot = c.create_string_buffer(0x1800000), Boot()
            regions = DolMap()
            c.memset(memory, 0xa5, len(memory))
            self.assertEqual(reader.library.orre_disc_reader_load_mem1_with_map(
                reader.handle, memory, len(memory), c.byref(boot), c.byref(regions)), 1)
            self.assertEqual([(row.address, row.size) for row in regions.regions[:regions.count]],
                             [(0x80003100, 32), (0x80004000, 16), (0x80003ff0, 0x40)])
            self.assertEqual(memory.raw[0x3ff0:0x4000], bytes(16))
            self.assertEqual(memory.raw[0x4000:0x4010], b'data' * 4)
            self.assertEqual(memory.raw[0x4010:0x4030], bytes(32))
            self.assertEqual(boot.arena_low, 0x80004040)
            self.assertEqual(boot.loaded_bytes, 48)

    def test_load_rejects_wrong_memory_size(self):
        with NativeReader(image()) as reader:
            memory, boot = c.create_string_buffer(b'guard'), Boot()
            self.assertEqual(reader.library.orre_disc_reader_load_mem1(reader.handle, memory, len(memory), c.byref(boot)), 0)
            self.assertEqual(memory.value, b'guard')
            self.assertEqual(boot.entry, 0)

    def test_load_failure_clears_memory(self):
        data = bytearray(image())
        put32(data, 0x10e0, 0x80009900)
        with NativeReader(data) as reader:
            memory, boot = c.create_string_buffer(0x1800000), Boot()
            regions = DolMap()
            c.memset(memory, 0xa5, len(memory))
            c.memset(c.byref(regions), 0xa5, c.sizeof(regions))
            self.assertEqual(reader.library.orre_disc_reader_load_mem1_with_map(
                reader.handle, memory, len(memory), c.byref(boot), c.byref(regions)), 0)
            self.assertEqual(memory.raw, bytes(len(memory)))
            self.assertEqual(boot.entry, 0)
            self.assertEqual(regions.count, 0)

    def test_load_protects_boot_information(self):
        data = bytearray(image())
        put32(data, 0x1048, 0x80002000)
        put32(data, 0x10e0, 0x80002000)
        with NativeReader(data) as reader:
            memory, boot = c.create_string_buffer(0x1800000), Boot()
            self.assertEqual(reader.library.orre_disc_reader_load_mem1(reader.handle, memory, len(memory), c.byref(boot)), 0)
            self.assertIn('起動情報', reader.library.orre_disc_reader_error(reader.handle).decode('utf-8'))


    def test_dol_revision_iso_and_rvz(self):
        data = image()
        expected = hashlib.sha1(data[0x1000:0x1120]).digest()
        for encoded in [data, rvz(data), rvz(data, 5, mixed=True)]:
            with NativeReader(encoded) as reader:
                revision = reader.revision()
                self.assertEqual(revision.game_id, b'GXXE01')
                self.assertEqual(revision.dol_size, 0x120)
                self.assertEqual(bytes(revision.dol_sha1), expected)
                self.assertFalse(reader.library.orre_disc_revision_is_pinned_xd(c.byref(revision)))

    def test_dol_revision_includes_gap_and_uses_maximum_end(self):
        data = bytearray(image())
        put32(data, 0x1000, 0x300)  # 最初のセクションがファイルでは後にある。
        put32(data, 0x101c, 0x200)
        put32(data, 0x1064, 0x80005000)
        put32(data, 0x10ac, 16)
        data[0x1290] = 42  # セクションに含まれない隙間もDOLファイルの照合に含む。
        with NativeReader(rvz(data)) as reader:
            revision = reader.revision()
            self.assertEqual(revision.dol_size, 0x320)
            self.assertEqual(bytes(revision.dol_sha1), hashlib.sha1(data[0x1000:0x1320]).digest())

    def test_dol_revision_rejects_unbounded_extent(self):
        data = bytearray(image())
        data.extend(bytes(32 * 1024 * 1024 + 0x2000 - len(data)))
        put32(data, 0x1000, 32 * 1024 * 1024)
        with NativeReader(data) as reader, self.assertRaisesRegex(DiscError, '版照合用DOL'):
            reader.revision()

    def test_pinned_revision_policy_with_synthetic_descriptor(self):
        # 比較条件だけの試験。実ROMが照合を通過したという証拠ではない。
        xd = NativeReader.library.orre_disc_revision_is_pinned_xd
        colosseum = NativeReader.library.orre_disc_revision_is_pinned_colosseum
        for game_id, sha1, check, other in (
            (b'GXXE01', 'ff9e752ead9914af0b363ae6c831a34ccce189d2', xd, colosseum),
            (b'GC6E01', '870e8b9693ca780782d80f22a6a4572d8ba9458f', colosseum, xd),
        ):
            with self.subTest(game_id=game_id):
                revision = Revision(game_id=game_id, dol_size=0x120)
                revision.dol_sha1[:] = bytes.fromhex(sha1)
                self.assertTrue(check(c.byref(revision)))
                self.assertFalse(other(c.byref(revision)))
                for field in ['disc_number', 'revision']:
                    setattr(revision, field, 1)
                    self.assertFalse(check(c.byref(revision)))
                    setattr(revision, field, 0)
                revision.game_id = b'GC6J01'
                self.assertFalse(check(c.byref(revision)))
                revision.game_id = game_id
                revision.dol_sha1[19] ^= 1
                self.assertFalse(check(c.byref(revision)))
                self.assertFalse(check(None))


    def test_named_file_reads_iso_and_rvz(self):
        for encoded in [image(), rvz(image()), rvz(image(), 5)]:
            with NativeReader(encoded) as reader:
                info = File()
                self.assertTrue(reader.library.orre_disc_reader_find(reader.handle, b'/folder/sample.bin', c.byref(info)))
                self.assertEqual((info.entry, info.offset, info.size, info.directory), (2, 0x5000, 8, 0))
                data = c.create_string_buffer(8)
                self.assertTrue(reader.library.orre_disc_reader_read_file(reader.handle, info.entry, 0, data, 8))
                self.assertEqual(data.raw, b'example!')

    def test_path_traversal_within_disc(self):
        with NativeReader(rvz(image())) as reader:
            for path, entry in [(b'/', 0), (b'//folder/./SAMPLE.BIN', 2), (b'/folder/../ROOT.BIN', 3), (b'/../../root.bin', 3)]:
                info = File()
                self.assertTrue(reader.library.orre_disc_reader_find(reader.handle, path, c.byref(info)), path)
                self.assertEqual(info.entry, entry)

    def test_file_read_bounds(self):
        with NativeReader(rvz(image())) as reader:
            data = c.create_string_buffer(b'guard')
            for entry, offset, length in [(2, 7, 2), (2, 9, 0), (0, 0, 0), (99, 0, 1)]:
                self.assertFalse(reader.library.orre_disc_reader_read_file(reader.handle, entry, offset, data, length))
                self.assertEqual(data.value, b'guard')
            self.assertTrue(reader.library.orre_disc_reader_read_file(reader.handle, 2, 8, None, 0))

    def test_missing_and_invalid_paths(self):
        with NativeReader(image()) as reader:
            for path in [b'/missing', b'/root.bin/child', b'x' * 4096]:
                info = File(entry=100)
                self.assertFalse(reader.library.orre_disc_reader_find(reader.handle, path, c.byref(info)))
                self.assertEqual(info.entry, 0)

    def test_sjis_component_preserves_trailing_ascii_byte(self):
        data = bytearray(image()); data[0x3000 + 48:0x3000 + 51] = b'\x83A\0'
        with NativeReader(rvz(data)) as reader:
            info = File()
            self.assertTrue(reader.library.orre_disc_reader_find(reader.handle, b'/\x83A/sample.bin', c.byref(info)))
            self.assertEqual(info.entry, 2)
            self.assertFalse(reader.library.orre_disc_reader_find(reader.handle, b'/\x83a/sample.bin', c.byref(info)))

    def test_entry_metadata_and_reload(self):
        with NativeReader(image()) as reader:
            info = File()
            self.assertTrue(reader.library.orre_disc_reader_entry(reader.handle, 1, c.byref(info)))
            self.assertEqual((info.entry, info.directory, info.size), (1, 1, 0))
            reader.inspect()
            self.assertTrue(reader.library.orre_disc_reader_entry(reader.handle, 3, c.byref(info)))
            self.assertEqual((info.offset, info.size, info.directory), (0x6000, 4, 0))


if __name__ == '__main__':
    unittest.main(verbosity=2)

"""ゲーム素材を含まない合成ISO/RVZによる開発用読み取り試験。"""
import bz2
from compression import zstd
import hashlib
import io
import lzma
from pathlib import Path
import random
import struct
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from disc_reference import DiscReader, DiscError, MAX_BLOCK, MAX_REQUEST, prng, unpack_rvz


def put32(buf, at, value):
    struct.pack_into('>I', buf, at, value)


def put64(buf, at, value):
    struct.pack_into('>Q', buf, at, value)


def image():
    """128KiB。命令を含まないDOL領域、入れ子のFSTと短いデータ。"""
    out = bytearray(0x20000)
    out[:6] = b'GXXE01'
    put32(out, 0x1c, 0xc2339f3d)
    put32(out, 0x420, 0x1000)
    put32(out, 0x424, 0x3000)
    names = b'folder\0sample.bin\0root.bin\0'
    fst = (struct.pack('>III', 0x01000000, 0, 4) +
           struct.pack('>III', 0x01000000, 0, 3) +
           struct.pack('>III', 7, 0x5000, 8) +
           struct.pack('>III', 18, 0x6000, 4) + names)
    put32(out, 0x428, len(fst))
    out[0x3000:0x3000 + len(fst)] = fst
    put32(out, 0x1000, 0x100)
    put32(out, 0x1048, 0x80003100)
    put32(out, 0x1090, 0x20)
    put32(out, 0x10d8, 0x80004000)
    put32(out, 0x10dc, 16)
    put32(out, 0x10e0, 0x80003100)
    out[0x5000:0x5008] = b'example!'
    out[0x6000:0x6004] = b'root'
    out[0x7ffc:0x8004] = b'boundary'
    return bytes(out)


def compressor(codec):
    if codec == 0:
        return lambda x: x, b''
    if codec == 2:
        return bz2.compress, b''
    if codec == 3:
        filters = [{'id': lzma.FILTER_LZMA1, 'dict_size': 1 << 20, 'lc': 3, 'lp': 0, 'pb': 2}]
        return lambda x: lzma.compress(x, format=lzma.FORMAT_RAW, filters=filters), b'\x5d\0\0\x10\0'
    if codec == 4:
        filters = [{'id': lzma.FILTER_LZMA2, 'dict_size': 1 << 20}]
        return lambda x: lzma.compress(x, format=lzma.FORMAT_RAW, filters=filters), b'\x10'
    return zstd.compress, b''


def rvz(data, codec=5, literal_pack=False, mixed=False, packed_blocks=None):
    compress, properties = compressor(codec)
    # 表は全体圧縮。チャンクは圧縮・非圧縮・ゼロ省略を混在可能。
    out = bytearray(0x48 + 0xdc)
    groups = bytearray()
    for index, at in enumerate(range(0, len(data), 0x8000)):
        chunk = data[at:at + 0x8000]
        if not any(chunk):
            groups.extend(struct.pack('>III', 0, 0, 0))
            continue
        if packed_blocks and index in packed_blocks:
            payload = packed_blocks[index]
            packed_size = len(payload)
        else:
            payload = struct.pack('>I', len(chunk)) + chunk if literal_pack else chunk
            packed_size = len(payload) if literal_pack else 0
        compressed = not mixed or index % 2 == 0
        stored = compress(payload) if compressed else payload
        out.extend(bytes((-len(out)) % 4))
        groups.extend(struct.pack('>III', len(out) // 4, len(stored) | (0x80000000 if compressed else 0), packed_size))
        out.extend(stored)
    raw = struct.pack('>QQII', 0x80, len(data) - 0x80, 0, len(groups) // 12)
    raw_offset = len(out)
    raw = compress(raw)
    out.extend(raw)
    group_offset = len(out)
    groups_compressed = compress(groups)
    out.extend(groups_compressed)
    h = bytearray(0xdc)
    put32(h, 0, 1)
    put32(h, 4, codec)
    put32(h, 0xc, 0x8000)
    h[0x10:0x90] = data[:0x80]
    h[0xa0:0xb4] = hashlib.sha1(b'').digest()
    put32(h, 0xb4, 1)
    put64(h, 0xb8, raw_offset)
    put32(h, 0xc0, len(raw))
    put32(h, 0xc4, len(groups) // 12)
    put64(h, 0xc8, group_offset)
    put32(h, 0xd0, len(groups_compressed))
    h[0xd4] = len(properties)
    h[0xd5:0xd5 + len(properties)] = properties
    out[0x48:0x124] = h
    out[:4] = b'RVZ\x01'
    put32(out, 4, 0x01000000)
    put32(out, 8, 0x00030000)
    put32(out, 0xc, len(h))
    put64(out, 0x24, len(data))
    put64(out, 0x2c, len(out))
    rehash(out)
    return bytes(out)


def rehash(out):
    size = struct.unpack_from('>I', out, 0xc)[0]
    out[0x10:0x24] = hashlib.sha1(out[0x48:0x48 + size]).digest()
    out[0x34:0x48] = hashlib.sha1(out[:0x34]).digest()


class DiscReferenceTests(unittest.TestCase):
    def test_iso_layout(self):
        reader = DiscReader(io.BytesIO(image()))
        layout = reader.inspect_layout()
        self.assertEqual(layout['ゲームID'], 'GXXE01')
        self.assertEqual(layout['DOL開始アドレス'], 0x80003100)
        self.assertEqual(layout['DOLセクション'][0]['サイズ'], 32)
        self.assertEqual(layout['ファイル数'], 2)
        self.assertEqual(layout['FST項目数'], 4)

    def check_codec(self, codec):
        data = image()
        reader = DiscReader(io.BytesIO(rvz(data, codec)))
        self.assertEqual(reader.inspect_layout()['ファイル数'], 2)
        self.assertEqual(reader.read(0, len(data)), data)
        # ヘッダー境界、圧縮チャンク境界、末尾、不規則な順序。
        for at, count in [(0x78, 20), (0x7ffc, 8), (0xffff, 2), (len(data), 0), (0x5000, 8)]:
            self.assertEqual(reader.read(at, count), data[at:at + count])
        rng = random.Random(901)
        for _ in range(30):
            at = rng.randrange(len(data))
            count = min(4101, len(data) - at)
            self.assertEqual(reader.read(at, count), data[at:at + count])
        self.assertLessEqual(len(reader.cache), 2)

    def test_none(self): self.check_codec(0)
    def test_bzip2(self): self.check_codec(2)
    def test_lzma(self): self.check_codec(3)
    def test_lzma2(self): self.check_codec(4)
    def test_zstd(self): self.check_codec(5)

    def test_mixed_and_literal_pack(self):
        data = image()
        reader = DiscReader(io.BytesIO(rvz(data, 5, literal_pack=True, mixed=True)))
        self.assertEqual(reader.read(0, len(data)), data)

    def test_partial_last_chunk(self):
        data = image()[:0x18679]
        reader = DiscReader(io.BytesIO(rvz(data)))
        self.assertEqual(reader.read(0x7fff, len(data) - 0x7fff), data[0x7fff:])

    def test_bad_header1_hash(self):
        data = bytearray(rvz(image()))
        data[8] ^= 1
        with self.assertRaisesRegex(DiscError, '第1ヘッダーのSHA'):
            DiscReader(io.BytesIO(data))

    def test_bad_header2_hash(self):
        data = bytearray(rvz(image()))
        data[0x70] ^= 1
        with self.assertRaisesRegex(DiscError, '第2ヘッダーのSHA'):
            DiscReader(io.BytesIO(data))

    def test_bad_physical_size(self):
        with self.assertRaisesRegex(DiscError, '実ファイル長'):
            DiscReader(io.BytesIO(rvz(image()) + b'x'))

    def test_future_version(self):
        data = bytearray(rvz(image()))
        put32(data, 8, 0x02000000)
        rehash(data)
        with self.assertRaisesRegex(DiscError, 'バージョン'):
            DiscReader(io.BytesIO(data))

    def test_bad_chunk_size(self):
        data = bytearray(rvz(image()))
        put32(data, 0x48 + 0xc, 0x9000)
        rehash(data)
        with self.assertRaisesRegex(DiscError, 'チャンクサイズ'):
            DiscReader(io.BytesIO(data))

    def test_metadata_count_limit(self):
        data = bytearray(rvz(image()))
        put32(data, 0x48 + 0xc4, 0xffffffff)
        rehash(data)
        with self.assertRaisesRegex(DiscError, '件数'):
            DiscReader(io.BytesIO(data))

    def test_bad_metadata_stream(self):
        data = bytearray(rvz(image()))
        at = struct.unpack_from('>Q', data, 0x48 + 0xb8)[0]
        data[at] ^= 255
        with self.assertRaises(DiscError):
            DiscReader(io.BytesIO(data))

    def test_logical_read_bounds(self):
        reader = DiscReader(io.BytesIO(rvz(image())))
        for at, size in [(-1, 4), (0, -1), (len(image()), 1), (0, MAX_REQUEST + 1)]:
            with self.subTest(at=at, size=size), self.assertRaises(DiscError):
                reader.read(at, size)

    def test_dol_address_bounds(self):
        data = bytearray(image())
        put32(data, 0x1048, 0x817ffff0)
        with self.assertRaisesRegex(DiscError, 'MEM1'):
            DiscReader(io.BytesIO(data)).inspect_layout()

    def test_dol_entry_bounds(self):
        data = bytearray(image())
        put32(data, 0x10e0, 0x80009900)
        with self.assertRaisesRegex(DiscError, '開始アドレス'):
            DiscReader(io.BytesIO(data)).inspect_layout()

    def test_fst_name_termination(self):
        data = bytearray(image())
        end = 0x3000 + struct.unpack_from('>I', data, 0x428)[0]
        data[0x3000 + 48:end] = b'x' * (end - 0x3000 - 48)
        with self.assertRaisesRegex(DiscError, 'ファイル名'):
            DiscReader(io.BytesIO(data)).inspect_layout()

    def test_fst_file_bounds(self):
        data = bytearray(image())
        put32(data, 0x3000 + 24 + 8, 0xffffffff)
        with self.assertRaisesRegex(DiscError, 'FSTファイル'):
            DiscReader(io.BytesIO(data)).inspect_layout()

    def test_fst_parent_bounds(self):
        data = bytearray(image())
        put32(data, 0x3000 + 12 + 4, 1)
        with self.assertRaisesRegex(DiscError, '親子関係'):
            DiscReader(io.BytesIO(data)).inspect_layout()

    def test_packing_literal(self):
        self.assertEqual(unpack_rvz(b'\0\0\0\3abc\0\0\0\2de', 5, 0), b'abcde')

    def test_packing_zero_seed(self):
        self.assertEqual(unpack_rvz(struct.pack('>I', 0x80000025) + bytes(68), 37, 0x8013), bytes(37))

    def test_packing_bad_bounds(self):
        for data, size in [(b'\0', 4), (b'\0\0\0\5abcd', 4), (b'\0\0\0\4abc', 4), (b'\0\0\0\0', 4), (b'\x80\0\0\4' + bytes(67), 4)]:
            with self.subTest(data=data), self.assertRaises(DiscError):
                unpack_rvz(data, size, 0)

    def test_prng_offset(self):
        seed = struct.pack('>17I', *range(17))
        stream = prng(seed, 4001, 0)
        self.assertEqual(prng(seed, 1000, 0x8000 + 3001), stream[3001:4001])
        self.assertNotEqual(stream, bytes(4001))

    def test_prng_dolphin_golden(self):
        # 固定版Dolphin 7cac5416のCC0 PRNGソースを未改変で別途コンパイルした出力。
        # Commonの型・バイト順・assertだけ試験用ヘッダーを使用。40000バイトのSHA-256。
        seed = struct.pack('>17I', *range(17))
        data = prng(seed, 40000, 0)
        self.assertEqual(hashlib.sha256(data).hexdigest(),
                         '78ca954aad49aa78123c474783f4c93e480d71b45dbc402713b9b95413803b62')


if __name__ == '__main__':
    unittest.main(verbosity=2)

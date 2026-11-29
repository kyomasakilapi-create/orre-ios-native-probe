"""ISO/RVZの読み取りとDOL/FST構造確認。Python 3.14以降の開発用参照実装。

GameCubeのみ。ディスク内容を実行・書換・送信しない。
形式の根拠は固定版Dolphinのdocs/WiaAndRvz.md。Dolphinの実装コードは取り込まない。
"""
import argparse
import bisect
import bz2
from collections import OrderedDict
from compression import zstd
import hashlib
import io
import json
import lzma
from pathlib import Path
import struct

MAX_BLOCK = 32 * 1024 * 1024
MAX_TABLE = 32 * 1024 * 1024
MAX_REQUEST = 32 * 1024 * 1024
CODECS = {0: "非圧縮", 2: "BZIP2", 3: "LZMA", 4: "LZMA2", 5: "Zstandard"}


class DiscError(ValueError):
    pass


def require(ok, message):
    if not ok:
        raise DiscError(message)


def u32(data, at):
    return struct.unpack_from(">I", data, at)[0]


def u64(data, at):
    return struct.unpack_from(">Q", data, at)[0]


def prng(seed, count, offset):
    """RVZのパディング。2番目の出力バイトは16ではなく18ビットシフト。"""
    require(len(seed) == 68 and 0 <= count <= MAX_BLOCK, "PRNGの範囲が不正です")
    words = list(struct.unpack(">17I", seed)) + [0] * (521 - 17)
    for i in range(17, 521):
        words[i] = ((words[i - 17] << 23) ^ (words[i - 16] >> 9) ^ words[i - 1]) & 0xffffffff

    def advance():
        for i in range(32):
            words[i] ^= words[i + 489]
        for i in range(32, 521):
            words[i] ^= words[i - 32]

    for _ in range(4):
        advance()
    skip = offset % 0x8000
    result = bytearray()
    while len(result) < count + skip:
        for word in words:
            result.extend((word >> 24, (word >> 18) & 255, (word >> 8) & 255, word & 255))
        advance()
    return bytes(result[skip:skip + count])


def unpack_rvz(data, size, disc_offset):
    require(0 <= size <= MAX_BLOCK, "展開サイズが上限を超えています")
    result = bytearray()
    pos = 0
    while pos < len(data):
        require(pos + 4 <= len(data), "RVZパックの長さが切れています")
        length = u32(data, pos)
        pos += 4
        random = bool(length & 0x80000000)
        length &= 0x7fffffff
        require(length > 0 and length <= size - len(result), "RVZパックの出力範囲が不正です")
        encoded_size = 68 if random else length
        require(encoded_size <= len(data) - pos, "RVZパックのデータが切れています")
        piece = data[pos:pos + encoded_size]
        result.extend(prng(piece, length, disc_offset + len(result)) if random else piece)
        pos += encoded_size
    require(len(result) == size, "RVZパックの展開サイズが一致しません")
    return bytes(result)


class DiscReader:
    """呼出側所有のseek可能ファイル。最後に読んだ最大2ブロックを保持する。"""
    def __init__(self, file):
        self.file = file
        file.seek(0, io.SEEK_END)
        self.physical_size = file.tell()
        self.cache = OrderedDict()
        self.rvz = False
        self.logical_size = self.physical_size
        header = self._physical(0, min(self.physical_size, 0x48))
        if header[:4] == b"RVZ\x01":
            self.rvz = True
            self._open_rvz(header)
        else:
            require(self.physical_size >= 0x440, "ISOヘッダーが短すぎます")
        disc_header = self.read(0, 0x80)
        require(u32(disc_header, 0x1c) == 0xc2339f3d, "GameCubeディスクではありません")
        require(all(48 <= c <= 57 or 65 <= c <= 90 for c in disc_header[:6]), "ゲームIDが不正です")
        self.game_id = disc_header[:6].decode("ascii")

    def _physical(self, offset, size):
        require(0 <= offset <= self.physical_size and 0 <= size <= MAX_REQUEST
                and size <= self.physical_size - offset, "物理ファイルの範囲外です")
        self.file.seek(offset)
        data = self.file.read(size)
        require(len(data) == size, "ファイルの読み取りが途中で終了しました")
        return data

    def _decompress(self, data, size, codec=None):
        require(0 <= size <= MAX_TABLE, "展開するブロックが大きすぎます")
        codec = self.codec if codec is None else codec
        if codec == 0:
            result = data
        else:
            try:
                if codec == 2:
                    decoder = bz2.BZ2Decompressor()
                elif codec in (3, 4):
                    decoder = lzma.LZMADecompressor(format=lzma.FORMAT_RAW, filters=self.filters)
                elif codec == 5:
                    decoder = zstd.ZstdDecompressor(options={zstd.DecompressionParameter.window_log_max: 25})
                else:
                    raise DiscError("未対応の圧縮方式です")
                result = decoder.decompress(data, max_length=size + 1)
                require(decoder.eof and not decoder.unused_data, "圧縮フレームの終端が一致しません")
            except (OSError, EOFError, lzma.LZMAError, zstd.ZstdError) as error:
                raise DiscError("圧縮データを展開できません") from error
        require(len(result) == size, "圧縮データの展開サイズが一致しません")
        return result

    def _open_rvz(self, header):
        require(len(header) == 0x48, "RVZヘッダーが短すぎます")
        require(hashlib.sha1(header[:0x34]).digest() == header[0x34:0x48], "RVZ第1ヘッダーのSHA-1が一致しません")
        require(u32(header, 8) <= 0x01000000 and u32(header, 4) >= 0x00030000,
                "未対応のRVZバージョンです")
        require(u64(header, 0x2c) == self.physical_size, "RVZの申告サイズと実ファイル長が一致しません")
        self.logical_size = u64(header, 0x24)
        require(0x440 <= self.logical_size <= 0x57058000, "GameCubeディスクの長さが範囲外です")
        hsize = u32(header, 0xc)
        require(0xd5 <= hsize <= 0x10000, "RVZ第2ヘッダーのサイズが不正です")
        h = self._physical(0x48, hsize)
        require(hashlib.sha1(h).digest() == header[0x10:0x24], "RVZ第2ヘッダーのSHA-1が一致しません")
        require(u32(h, 0) == 1 and u32(h, 0x90) == 0, "GameCube以外のRVZには対応していません")
        require(h[0xa0:0xb4] == hashlib.sha1(b"").digest(), "空のパーティション表のSHA-1が一致しません")
        self.codec = u32(h, 4)
        self.chunk = u32(h, 0xc)
        require(self.codec in CODECS, "未対応のRVZ圧縮方式です")
        require(0x8000 <= self.chunk <= MAX_BLOCK and
                ((self.chunk < 0x200000 and self.chunk & (self.chunk - 1) == 0) or self.chunk % 0x200000 == 0),
                "RVZチャンクサイズが不正か、実装の上限を超えています")
        require(h[0xd4] <= 7 and 0xd5 + h[0xd4] <= len(h), "圧縮パラメーターが切れています")
        properties = h[0xd5:0xd5 + h[0xd4]]
        self.filters = None
        if self.codec == 3:
            require(len(properties) == 5 and properties[0] < 225, "LZMAパラメーターが不正です")
            prop = properties[0]
            dictionary = int.from_bytes(properties[1:], "little")
            require(dictionary <= MAX_BLOCK, "LZMA辞書が実装の上限を超えています")
            self.filters = [{"id": lzma.FILTER_LZMA1, "dict_size": max(dictionary, 4096),
                             "lc": prop % 9, "lp": (prop // 9) % 5, "pb": prop // 45}]
        elif self.codec == 4:
            require(len(properties) == 1 and properties[0] <= 40, "LZMA2パラメーターが不正です")
            prop = properties[0]
            dictionary = 0xffffffff if prop == 40 else (2 | (prop & 1)) << (prop // 2 + 11)
            require(dictionary <= MAX_BLOCK, "LZMA2辞書が実装の上限を超えています")
            self.filters = [{"id": lzma.FILTER_LZMA2, "dict_size": dictionary}]
        else:
            require(not properties, "不要な圧縮パラメーターがあります")
        nr, ng = u32(h, 0xb4), u32(h, 0xc4)
        require(0 < nr <= MAX_TABLE // 24 and 0 < ng <= MAX_TABLE // 12, "RVZ表の件数が範囲外です")
        raw = self._decompress(self._physical(u64(h, 0xb8), u32(h, 0xc0)), nr * 24)
        groups = self._decompress(self._physical(u64(h, 0xc8), u32(h, 0xd0)), ng * 12)
        self.groups = list(struct.iter_unpack(">III", groups))
        self.raw = []
        previous_end = 0x80
        for offset, size, first, count in struct.iter_unpack(">QQII", raw):
            if not size:
                continue
            require(offset == previous_end and size <= self.logical_size - offset, "RVZ領域に隙間・重複・範囲外があります")
            start = offset & ~0x7fff
            end = offset + size
            require(count == (end - start + self.chunk - 1) // self.chunk and first + count <= ng,
                    "RVZブロック表の参照が範囲外です")
            self.raw.append((offset, end, start, first, count))
            previous_end = end
        require(previous_end == self.logical_size, "RVZの領域がディスク末尾までありません")
        self.ends = [r[1] for r in self.raw]
        for offset4, stored, packed in self.groups:
            require(packed <= MAX_BLOCK, "RVZパックサイズが上限を超えています")
            size = stored & 0x7fffffff
            require(size <= MAX_BLOCK and offset4 * 4 <= self.physical_size and size <= self.physical_size - offset4 * 4,
                    "RVZブロックの物理範囲が不正です")
        self.header = h[0x10:0x90]

    def _group(self, index, expected, offset):
        key = (index, expected, offset)
        if key in self.cache:
            self.cache.move_to_end(key)
            return self.cache[key]
        physical, stored, packed = self.groups[index]
        length = stored & 0x7fffffff
        if not length:
            data = bytes(expected)
        else:
            codec = self.codec if stored & 0x80000000 else 0
            data = self._decompress(self._physical(physical * 4, length), packed or expected, codec)
            if packed:
                data = unpack_rvz(data, expected, offset)
        self.cache[key] = data
        while len(self.cache) > 2:
            self.cache.popitem(last=False)
        return data

    def read(self, offset, size):
        require(0 <= offset <= self.logical_size and 0 <= size <= MAX_REQUEST
                and size <= self.logical_size - offset, "ディスクの読み取り範囲外です")
        if not self.rvz:
            return self._physical(offset, size)
        output = bytearray()
        if offset < 0x80:
            count = min(size, 0x80 - offset)
            output.extend(self.header[offset:offset + count])
            offset += count
            size -= count
        while size:
            index = bisect.bisect_right(self.ends, offset)
            require(index < len(self.raw), "RVZの対象領域が見つかりません")
            low, end, start, first, _ = self.raw[index]
            require(low <= offset < end, "RVZ領域の範囲外です")
            group = (offset - start) // self.chunk
            block_offset = start + group * self.chunk
            expected = min(self.chunk, end - block_offset)
            block = self._group(first + group, expected, block_offset)
            at = offset - block_offset
            count = min(size, len(block) - at)
            require(count > 0, "RVZ読み取りが進みません")
            output.extend(block[at:at + count])
            offset += count
            size -= count
        return bytes(output)

    def inspect_layout(self):
        header = self.read(0, 0x440)
        dol_offset, fst_offset, fst_size = struct.unpack_from(">III", header, 0x420)
        require(dol_offset >= 0x440 and fst_offset >= 0x440 and 12 <= fst_size <= MAX_TABLE,
                "DOL/FSTの位置またはサイズが不正です")
        dol = self.read(dol_offset, 0x100)
        sections = []
        for i in range(18):
            size = u32(dol, 0x90 + i * 4)
            if not size:
                continue
            offset, address = u32(dol, i * 4), u32(dol, 0x48 + i * 4)
            require(offset >= 0x100 and offset + size <= self.logical_size - dol_offset,
                    "DOLセクションのファイル範囲が不正です")
            require(0x80000000 <= address < 0x81800000 and size <= 0x81800000 - address,
                    "DOLセクションがMEM1の範囲外です")
            require(not any(address < s['終了アドレス'] and s['アドレス'] < address + size for s in sections),
                    "DOLセクションのメモリー範囲が重複しています")
            sections.append({'種別': 'コード' if i < 7 else 'データ', 'アドレス': address,
                             '終了アドレス': address + size, 'サイズ': size})
        entry = u32(dol, 0xe0)
        require(any(s['種別'] == 'コード' and s['アドレス'] <= entry < s['終了アドレス'] for s in sections),
                "DOLの開始アドレスがコードセクション内にありません")
        bss_address, bss_size = u32(dol, 0xd8), u32(dol, 0xdc)
        require(not bss_size or (0x80000000 <= bss_address < 0x81800000 and bss_size <= 0x81800000 - bss_address),
                "DOLのBSSがMEM1の範囲外です")
        fst = self.read(fst_offset, fst_size)
        count = u32(fst, 8)
        require(fst[0] == 1 and u32(fst, 4) == 0 and 1 <= count <= len(fst) // 12, "FSTルートが不正です")
        strings = count * 12
        dirs = [(0, count, '')]
        files = []
        for i in range(1, count):
            while i >= dirs[-1][1]:
                dirs.pop()
            word, a, b = struct.unpack_from(">III", fst, i * 12)
            require(word >> 24 in (0, 1), "FSTの種別が不正です")
            name_offset = strings + (word & 0xffffff)
            require(strings <= name_offset < len(fst), "FSTのファイル名が範囲外です")
            name_end = fst.find(b'\0', name_offset, min(name_offset + 1024, len(fst)))
            require(name_end > name_offset, "FSTのファイル名が切れているか空です")
            name = fst[name_offset:name_end].decode('shift_jis', errors='replace')
            require('/' not in name and '\\' not in name and name not in ('.', '..'), "FSTの名前が不正です")
            path = dirs[-1][2] + name
            if word >> 24:
                require(a == dirs[-1][0] and i < b <= dirs[-1][1], "FSTディレクトリーの親子関係が不正です")
                dirs.append((i, b, path + '/'))
            else:
                require(a <= self.logical_size and b <= self.logical_size - a, "FSTファイルがディスクの範囲外です")
                files.append({'名前': path, 'オフセット': a, 'サイズ': b})
        return {'ゲームID': self.game_id, '形式': 'RVZ' if self.rvz else 'ISO/GCM',
                '圧縮方式': CODECS[self.codec] if self.rvz else '非圧縮', '物理サイズ': self.physical_size,
                'ディスクサイズ': self.logical_size, 'DOL位置': dol_offset, 'DOL開始アドレス': entry,
                'DOLセクション': sections, 'BSSサイズ': bss_size, 'FST項目数': count, 'ファイル数': len(files),
                '確認範囲': '構造と参照範囲。全ファイルの内容・原版との一致・ゲーム実行は未検証'}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('disc', type=Path)
    args = parser.parse_args()
    try:
        with args.disc.open('rb') as file:
            print(json.dumps(DiscReader(file).inspect_layout(), ensure_ascii=False, indent=2))
    except (OSError, ValueError) as error:
        parser.exit(1, f'確認できませんでした: {error}\n')


if __name__ == '__main__':
    main()

/* 独自実装。形式の根拠: 固定版Dolphin docs/WiaAndRvz.md。
 * Zstandardは別途固定SHAで取得し、BSD許諾で静的にリンクする。 */
#include "disc_reader.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zstd.h>
#if defined(__APPLE__)
#include <CommonCrypto/CommonDigest.h>
#elif defined(_WIN32)
#include <windows.h>
#include <bcrypt.h>
#else
#error SHA-1バックエンドはWindowsとApple向けです
#endif

#define LIMIT (32u * 1024u * 1024u)
typedef struct { uint64_t offset, end, start; uint32_t first, count; } Raw;
typedef struct { uint64_t offset; uint32_t stored, packed; } Group;
struct OrreDiscReader {
    OrreReadAt read_at;
    void *context;
    uint64_t physical_size, logical_size;
    int rvz;
    uint32_t codec, chunk, raw_count, group_count;
    Raw *raw;
    Group *groups;
    unsigned char header[128], *cache;
    uint32_t cache_index;
    size_t cache_size;
    uint64_t cache_offset;
    unsigned char *fst;
    uint32_t fst_size, fst_count;
    char error[256];
};

static uint32_t be32(const unsigned char *p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static uint64_t be64(const unsigned char *p) { return (uint64_t)be32(p) << 32 | be32(p + 4); }
static int fail(OrreDiscReader *r, const char *message) {
    snprintf(r->error, sizeof(r->error), "%s", message);
    return 0;
}
static int hash1(const void *data, size_t size, unsigned char digest[20]) {
    if (size > LIMIT) return 0;
#if defined(__APPLE__)
    return CC_SHA1(data, (CC_LONG)size, digest) != NULL;
#elif defined(_WIN32)
    BCRYPT_ALG_HANDLE algorithm = NULL;
    BCRYPT_HASH_HANDLE hash = NULL;
    int success = 0;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA1_ALGORITHM, NULL, 0) < 0) return 0;
    if (BCryptCreateHash(algorithm, &hash, NULL, 0, NULL, 0, 0) >= 0 &&
        BCryptHashData(hash, (PUCHAR)data, (ULONG)size, 0) >= 0 &&
        BCryptFinishHash(hash, digest, 20, 0) >= 0) success = 1;
    if (hash) BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return success;
#endif
}
int orre_disc_bytes_match_sha1(const void *bytes, size_t size, const uint8_t expected[20]) {
    unsigned char digest[20];
    return bytes && expected && hash1(bytes, size, digest) && memcmp(digest, expected, sizeof(digest)) == 0;
}
static int hash_matches(OrreDiscReader *r, const unsigned char *data, size_t size, const unsigned char *expected) {
    unsigned char digest[20];
    if (!hash1(data, size, digest)) return fail(r, "ヘッダーのSHA-1を計算できませんでした");
    return memcmp(digest, expected, 20) == 0 || fail(r, "RVZヘッダーのSHA-1が一致しません");
}
static int physical(OrreDiscReader *r, uint64_t offset, void *out, size_t size) {
    if (size > LIMIT || offset > r->physical_size || size > r->physical_size - offset)
        return fail(r, "物理ファイルの読み取り範囲が不正です");
    return !size || r->read_at(r->context, offset, out, size) || fail(r, "ファイルを最後まで読み取れませんでした");
}

/* 32MiBを上限として、単一フレームを期待サイズへ展開する。 */
static int decompress(OrreDiscReader *r, const unsigned char *in, size_t size,
                      unsigned char *out, size_t expected, uint32_t codec) {
    if (size > LIMIT || expected > LIMIT) return fail(r, "圧縮ブロックが実装の上限を超えています");
    if (!codec) {
        if (size != expected) return fail(r, "非圧縮ブロックのサイズが一致しません");
        memcpy(out, in, size);
        return 1;
    }
    if (codec != 5) return fail(r, "現在のiPhone版のRVZ展開は非圧縮とZstandardに対応しています");
    size_t frame = ZSTD_findFrameCompressedSize(in, size);
    if (ZSTD_isError(frame) || frame != size) return fail(r, "Zstandardフレームの終端が一致しません");
    ZSTD_DCtx *context = ZSTD_createDCtx();
    if (!context) return fail(r, "Zstandardの作業メモリーを確保できませんでした");
    size_t result = ZSTD_DCtx_setParameter(context, ZSTD_d_windowLogMax, 25);
    if (!ZSTD_isError(result)) result = ZSTD_decompressDCtx(context, out, expected, in, size);
    ZSTD_freeDCtx(context);
    return (!ZSTD_isError(result) && result == expected) || fail(r, "Zstandardの展開に失敗したか、サイズが一致しません");
}
static unsigned char *load_table(OrreDiscReader *r, uint64_t at, uint32_t compressed, uint32_t count, size_t unit) {
    if (!count || count > LIMIT / unit || !compressed || compressed > LIMIT) {
        fail(r, "RVZ表の件数またはサイズが範囲外です"); return NULL;
    }
    unsigned char *source = malloc(compressed), *out = malloc((size_t)count * unit);
    if (!source || !out) { fail(r, "RVZ表のメモリーを確保できませんでした"); free(source); free(out); return NULL; }
    int success = physical(r, at, source, compressed) && decompress(r, source, compressed, out, count * unit, r->codec);
    free(source);
    if (!success) { free(out); return NULL; }
    return out;
}
static void advance(uint32_t words[521]) {
    for (size_t i = 0; i < 32; ++i) words[i] ^= words[i + 489];
    for (size_t i = 32; i < 521; ++i) words[i] ^= words[i - 32];
}
static void padding(const unsigned char seed[68], unsigned char *out, size_t size, uint64_t offset) {
    uint32_t words[521];
    for (size_t i = 0; i < 17; ++i) words[i] = be32(seed + i * 4);
    for (size_t i = 17; i < 521; ++i) words[i] = (words[i - 17] << 23) ^ (words[i - 16] >> 9) ^ words[i - 1];
    for (int i = 0; i < 4; ++i) advance(words);
    size_t skip = (size_t)(offset % 0x8000), total = skip + size, position = 0, produced = 0;
    while (produced < total) {
        uint32_t word = words[position / 4];
        unsigned shift = position % 4 == 0 ? 24 : position % 4 == 1 ? 18 : position % 4 == 2 ? 8 : 0;
        unsigned char value = (unsigned char)(word >> shift);
        if (produced >= skip) out[produced - skip] = value;
        ++produced;
        if (++position == 521 * 4) { advance(words); position = 0; }
    }
}
static int unpack(OrreDiscReader *r, const unsigned char *source, size_t size,
                  unsigned char *out, size_t expected, uint64_t offset) {
    size_t at = 0, written = 0;
    while (at < size) {
        if (size - at < 4) return fail(r, "RVZパックの長さが切れています");
        uint32_t length = be32(source + at), random = length >> 31;
        length &= 0x7fffffff; at += 4;
        if (!length || length > expected - written) return fail(r, "RVZパックの出力範囲が不正です");
        size_t needed = random ? 68 : length;
        if (needed > size - at) return fail(r, "RVZパックのデータが切れています");
        if (random) padding(source + at, out + written, length, offset + written);
        else memcpy(out + written, source + at, length);
        at += needed; written += length;
    }
    return written == expected || fail(r, "RVZパックの展開サイズが一致しません");
}
static int open_rvz(OrreDiscReader *r, const unsigned char h1[72]) {
    if (!hash_matches(r, h1, 0x34, h1 + 0x34)) return 0;
    if (be32(h1 + 8) > 0x01000000 || be32(h1 + 4) < 0x00030000) return fail(r, "未対応のRVZバージョンです");
    if (be64(h1 + 0x2c) != r->physical_size) return fail(r, "RVZの申告サイズと実ファイル長が一致しません");
    r->logical_size = be64(h1 + 0x24);
    uint32_t hsize = be32(h1 + 0xc);
    if (r->logical_size < 0x440 || r->logical_size > 0x57058000 || hsize < 0xd5 || hsize > 0x10000)
        return fail(r, "GameCube RVZのヘッダーサイズが不正です");
    unsigned char *h = malloc(hsize), *raw = NULL, *groups = NULL;
    int success = 0;
    if (!h) return fail(r, "RVZヘッダーのメモリーを確保できませんでした");
    if (!physical(r, 72, h, hsize) || !hash_matches(r, h, hsize, h1 + 0x10)) goto done;
    if (be32(h) != 1 || be32(h + 0x90) != 0) { fail(r, "GameCube以外のRVZには未対応です"); goto done; }
    if (!hash_matches(r, (const unsigned char *)"", 0, h + 0xa0)) goto done;
    r->codec = be32(h + 4); r->chunk = be32(h + 0xc);
    if (r->codec != 0 && r->codec != 5) {
        snprintf(r->error, sizeof(r->error), "RVZ圧縮方式%uはiPhone版の展開にまだ未対応です（現在は0・5に対応）", r->codec); goto done;
    }
    if (h[0xd4] != 0) { fail(r, "不要なRVZ圧縮パラメーターがあります"); goto done; }
    if (r->chunk < 0x8000 || r->chunk > LIMIT ||
        (r->chunk < 0x200000 ? (r->chunk & (r->chunk - 1)) != 0 : r->chunk % 0x200000 != 0)) {
        fail(r, "RVZチャンクサイズが不正か、実装の上限を超えています"); goto done;
    }
    r->raw_count = be32(h + 0xb4); r->group_count = be32(h + 0xc4);
    raw = load_table(r, be64(h + 0xb8), be32(h + 0xc0), r->raw_count, 24);
    if (!raw) goto done;
    groups = load_table(r, be64(h + 0xc8), be32(h + 0xd0), r->group_count, 12);
    if (!groups) goto done;
    r->raw = calloc(r->raw_count, sizeof(Raw)); r->groups = calloc(r->group_count, sizeof(Group));
    if (!r->raw || !r->groups) { fail(r, "RVZ表のメモリーを確保できませんでした"); goto done; }
    uint64_t previous = 128;
    uint32_t nonempty = 0;
    for (uint32_t i = 0; i < r->raw_count; ++i) {
        const unsigned char *p = raw + (size_t)i * 24;
        uint64_t at = be64(p), size = be64(p + 8);
        if (!size) continue;
        if (at != previous || at > r->logical_size || size > r->logical_size - at) {
            fail(r, "RVZ領域に隙間・重複・範囲外があります"); goto done;
        }
        Raw *entry = &r->raw[nonempty++];
        entry->offset = at; entry->end = at + size; entry->start = at & ~UINT64_C(0x7fff);
        entry->first = be32(p + 16); entry->count = be32(p + 20);
        if (entry->count != (entry->end - entry->start + r->chunk - 1) / r->chunk ||
            entry->first > r->group_count || entry->count > r->group_count - entry->first) {
            fail(r, "RVZブロック表の参照が不正です"); goto done;
        }
        previous = entry->end;
    }
    r->raw_count = nonempty;
    if (previous != r->logical_size) { fail(r, "RVZの領域がディスク末尾までありません"); goto done; }
    for (uint32_t i = 0; i < r->group_count; ++i) {
        const unsigned char *p = groups + (size_t)i * 12;
        Group *g = &r->groups[i]; g->offset = (uint64_t)be32(p) * 4;
        g->stored = be32(p + 4); g->packed = be32(p + 8);
        uint32_t size = g->stored & 0x7fffffff;
        if (size > LIMIT || g->packed > LIMIT || g->offset > r->physical_size || size > r->physical_size - g->offset) {
            fail(r, "RVZブロックのサイズまたは物理範囲が不正です"); goto done;
        }
    }
    memcpy(r->header, h + 0x10, 128);
    success = 1;
done:
    free(h); free(raw); free(groups);
    return success;
}

OrreDiscReader *orre_disc_reader_open(OrreReadAt read_at, void *context, uint64_t size, char *error, size_t capacity) {
    OrreDiscReader *r = calloc(1, sizeof(*r));
    if (!r) { snprintf(error, capacity, "読み取り用メモリーを確保できませんでした"); return NULL; }
    r->read_at = read_at; r->context = context; r->physical_size = size; r->logical_size = size;
    unsigned char h[128];
    if (!read_at || size < 72) { fail(r, "ディスクファイルが短すぎます"); goto failed; }
    if (!physical(r, 0, h, 72)) goto failed;
    if (!memcmp(h, "RVZ\x01", 4)) {
        r->rvz = 1;
        if (!open_rvz(r, h)) goto failed;
    } else if (size < 0x440 || size > 0x57058000) { fail(r, "ISOのサイズが範囲外です"); goto failed; }
    if (!orre_disc_reader_read(r, 0, h, 128)) goto failed;
    if (be32(h + 28) != 0xc2339f3d) { fail(r, "GameCubeディスクではありません"); goto failed; }
    for (int i = 0; i < 6; ++i) if (!((h[i] >= '0' && h[i] <= '9') || (h[i] >= 'A' && h[i] <= 'Z'))) {
        fail(r, "ゲームIDが不正です"); goto failed;
    }
    return r;
failed:
    snprintf(error, capacity, "%s", r->error); orre_disc_reader_close(r); return NULL;
}
void orre_disc_reader_close(OrreDiscReader *r) {
    if (!r) return;
    free(r->raw); free(r->groups); free(r->cache); free(r->fst); free(r);
}
const char *orre_disc_reader_error(const OrreDiscReader *r) { return r->error; }

static int block(OrreDiscReader *r, uint32_t index, size_t expected, uint64_t offset) {
    if (r->cache && r->cache_index == index && r->cache_size == expected && r->cache_offset == offset) return 1;
    free(r->cache); r->cache = NULL; r->cache_size = 0;
    Group g = r->groups[index];
    size_t size = g.stored & 0x7fffffff;
    unsigned char *data = malloc(expected), *source = NULL, *packed = NULL;
    if (!data) return fail(r, "RVZブロックのメモリーを確保できませんでした");
    int success = 0;
    if (!size) { memset(data, 0, expected); success = 1; }
    else {
        source = malloc(size);
        packed = g.packed ? malloc(g.packed) : NULL;
        if (!source || (g.packed && !packed)) { fail(r, "RVZ圧縮ブロックのメモリーを確保できませんでした"); goto done; }
        if (!physical(r, g.offset, source, size) ||
            !decompress(r, source, size, packed ? packed : data, packed ? g.packed : expected, g.stored >> 31 ? r->codec : 0)) goto done;
        if (packed && !unpack(r, packed, g.packed, data, expected, offset)) goto done;
        success = 1;
    }
done:
    free(source); free(packed);
    if (!success) { free(data); return 0; }
    r->cache = data; r->cache_index = index; r->cache_size = expected; r->cache_offset = offset;
    return 1;
}
int orre_disc_reader_read(OrreDiscReader *r, uint64_t offset, void *destination, size_t size) {
    if (size > LIMIT || offset > r->logical_size || size > r->logical_size - offset || (!destination && size))
        return fail(r, "ディスクの読み取り範囲外です");
    if (!size) return 1;
    if (!r->rvz) return physical(r, offset, destination, size);
    unsigned char *out = destination;
    if (offset < 128) {
        size_t n = 128 - (size_t)offset; if (n > size) n = size;
        if (n) memcpy(out, r->header + offset, n);
        out += n; offset += n; size -= n;
    }
    while (size) {
        uint32_t low = 0, high = r->raw_count;
        while (low < high) { uint32_t middle = low + (high - low) / 2; if (r->raw[middle].end <= offset) low = middle + 1; else high = middle; }
        if (low >= r->raw_count || offset < r->raw[low].offset) return fail(r, "RVZの対象領域が見つかりません");
        Raw entry = r->raw[low];
        uint32_t group = (uint32_t)((offset - entry.start) / r->chunk);
        uint64_t at = entry.start + (uint64_t)group * r->chunk;
        size_t expected = entry.end - at < r->chunk ? (size_t)(entry.end - at) : r->chunk;
        if (group >= entry.count || !block(r, entry.first + group, expected, at)) return 0;
        size_t in_block = (size_t)(offset - at), n = expected - in_block;
        if (n > size) n = size;
        if (!n) return fail(r, "RVZ読み取りが進みません");
        memcpy(out, r->cache + in_block, n); out += n; offset += n; size -= n;
    }
    return 1;
}

static int mem1(uint32_t address, uint32_t size) { return address >= 0x80000000 && address < 0x81800000 && size <= 0x81800000 - address; }
int orre_disc_reader_inspect(OrreDiscReader *r, OrreDiscLayout *layout) {
    free(r->fst); r->fst = NULL; r->fst_count = r->fst_size = 0;
    unsigned char header[0x440], dol[256], scratch[16384];
    memset(layout, 0, sizeof(*layout));
    if (!orre_disc_reader_read(r, 0, header, sizeof(header))) return 0;
    memcpy(layout->game_id, header, 6); layout->rvz = r->rvz; layout->codec = r->codec; layout->chunk_size = r->chunk;
    layout->physical_size = r->physical_size; layout->logical_size = r->logical_size;
    uint32_t dol_offset = be32(header + 0x420), fst_offset = be32(header + 0x424), fst_size = be32(header + 0x428);
    if (dol_offset < 0x440 || fst_offset < 0x440 || fst_size < 12 || fst_size > LIMIT)
        return fail(r, "DOL/FSTの位置またはサイズが不正です");
    if (!orre_disc_reader_read(r, dol_offset, dol, sizeof(dol))) return 0;
    uint32_t addresses[18] = {0}, sizes[18] = {0};
    layout->dol_entry = be32(dol + 0xe0); int entry_found = 0;
    for (int i = 0; i < 18; ++i) {
        uint32_t size = be32(dol + 0x90 + i * 4), offset = be32(dol + i * 4), address = be32(dol + 0x48 + i * 4);
        if (!size) continue;
        uint64_t physical_at = (uint64_t)dol_offset + offset;
        if (offset < 256 || physical_at > r->logical_size || size > r->logical_size - physical_at || !mem1(address, size))
            return fail(r, "DOLセクションがファイルまたはMEM1の範囲外です");
        for (int j = 0; j < i; ++j) if (sizes[j] && address < addresses[j] + sizes[j] && addresses[j] < address + size)
            return fail(r, "DOLセクションのメモリー範囲が重複しています");
        addresses[i] = address; sizes[i] = size;
        if (i < 7) { ++layout->code_sections; if (address <= layout->dol_entry && layout->dol_entry < address + size) entry_found = 1; }
        else ++layout->data_sections;
        for (uint32_t consumed = 0; consumed < size;) {
            size_t n = size - consumed < sizeof(scratch) ? size - consumed : sizeof(scratch);
            if (!orre_disc_reader_read(r, physical_at + consumed, scratch, n)) return 0;
            consumed += (uint32_t)n; layout->dol_bytes_read += n;
        }
    }
    if (!entry_found) return fail(r, "DOLの開始アドレスがコードセクション内にありません");
    layout->bss_size = be32(dol + 0xdc);
    if (layout->bss_size && !mem1(be32(dol + 0xd8), layout->bss_size)) return fail(r, "DOLのBSSがMEM1の範囲外です");
    unsigned char *fst = malloc(fst_size);
    if (!fst) return fail(r, "FSTのメモリーを確保できませんでした");
    int success = 0;
    uint32_t *parents = NULL, *ends = NULL;
    if (!orre_disc_reader_read(r, fst_offset, fst, fst_size)) goto done;
    uint32_t count = be32(fst + 8);
    if (fst[0] != 1 || be32(fst + 4) != 0 || !count || count > fst_size / 12) { fail(r, "FSTルートが不正です"); goto done; }
    parents = malloc((size_t)count * 4); ends = malloc((size_t)count * 4);
    if (!parents || !ends) { fail(r, "FST階層のメモリーを確保できませんでした"); goto done; }
    parents[0] = 0; ends[0] = count; uint32_t depth = 0;
    for (uint32_t i = 1; i < count; ++i) {
        while (depth && i >= ends[depth]) --depth;
        const unsigned char *p = fst + (size_t)i * 12;
        uint32_t word = be32(p), a = be32(p + 4), b = be32(p + 8), name = word & 0xffffff;
        uint64_t name_at = (uint64_t)count * 12 + name;
        if (word >> 24 > 1 || name_at >= fst_size) { fail(r, "FSTの種別または名前の範囲が不正です"); goto done; }
        size_t available = fst_size - (size_t)name_at; if (available > 1024) available = 1024;
        const unsigned char *first = fst + name_at, *end = memchr(first, 0, available);
        if (!end || end == first || (end - first == 1 && first[0] == '.') || (end - first == 2 && first[0] == '.' && first[1] == '.')) {
            fail(r, "FSTの名前が空・未終端・不正です"); goto done;
        }
        for (const unsigned char *q = first; q < end; ++q) {
            /* Shift-JISの後続バイト0x5cを区切りと誤認しない。名前をパスへ書き出す処理はない。 */
            if (((*q >= 0x81 && *q <= 0x9f) || (*q >= 0xe0 && *q <= 0xfc)) && q + 1 < end) { ++q; continue; }
            if (*q == '/' || *q == '\\') { fail(r, "FSTの名前に不正な区切りがあります"); goto done; }
        }
        if (word >> 24) {
            if (a != parents[depth] || b <= i || b > ends[depth]) { fail(r, "FSTディレクトリーの親子関係が不正です"); goto done; }
            ++depth; parents[depth] = i; ends[depth] = b;
        } else {
            if (a > r->logical_size || b > r->logical_size - a) { fail(r, "FSTファイルがディスクの範囲外です"); goto done; }
            ++layout->file_count;
        }
    }
    layout->fst_entries = count; success = 1;
    r->fst = fst; r->fst_count = count; r->fst_size = fst_size; fst = NULL;
done:
    free(fst); free(parents); free(ends); return success;
}

static int ensure_fst(OrreDiscReader *r) {
    OrreDiscLayout layout;
    return r->fst != NULL || orre_disc_reader_inspect(r, &layout);
}
int orre_disc_reader_entry(OrreDiscReader *r, uint32_t entry, OrreDiscFile *file) {
    if (!file) return fail(r, "ファイル情報の出力先がありません");
    memset(file, 0, sizeof(*file));
    if (!ensure_fst(r)) return 0;
    if (entry >= r->fst_count) return fail(r, "FSTの項目番号が範囲外です");
    const unsigned char *p = r->fst + (size_t)entry * 12;
    file->entry = entry; file->directory = p[0] != 0;
    if (!file->directory) { file->offset = be32(p + 4); file->size = be32(p + 8); }
    return 1;
}
const char *orre_disc_reader_entry_name(OrreDiscReader *r, uint32_t entry) {
    if (!ensure_fst(r) || entry >= r->fst_count) return NULL;
    if (!entry) return "";
    uint32_t name = be32(r->fst + (size_t)entry * 12) & 0xffffff;
    return (const char *)r->fst + (size_t)r->fst_count * 12 + name;
}
static int sjis_lead(unsigned char c) { return (c >= 0x81 && c <= 0x9f) || (c >= 0xe0 && c <= 0xfc); }
static unsigned char ascii_lower(unsigned char c) { return c >= 'A' && c <= 'Z' ? (unsigned char)(c + 32) : c; }
static int same_component(const unsigned char *a, const unsigned char *b, size_t length) {
    for (size_t i = 0; i < length; ++i) {
        if (sjis_lead(a[i]) || sjis_lead(b[i])) {
            if (a[i] != b[i] || i + 1 >= length || a[i + 1] != b[i + 1]) return 0;
            ++i;
        } else if (ascii_lower(a[i]) != ascii_lower(b[i])) return 0;
    }
    return 1;
}
int orre_disc_reader_find(OrreDiscReader *r, const char *path, OrreDiscFile *file) {
    if (!path || !file) return fail(r, "ファイル名または出力先がありません");
    memset(file, 0, sizeof(*file));
    size_t total = 0;
    while (total < 4096 && path[total]) ++total;
    if (total == 4096) return fail(r, "ディスク内パスが長すぎます");
    if (!ensure_fst(r)) return 0;
    uint32_t current_entry = 0; const unsigned char *cursor = (const unsigned char *)path;
    while (*cursor) {
        while (*cursor == '/') ++cursor;
        if (!*cursor) break;
        if (!r->fst[(size_t)current_entry * 12]) return fail(r, "ファイルの中をディレクトリーとして探索できません");
        const unsigned char *end = cursor; while (*end && *end != '/') ++end;
        size_t length = (size_t)(end - cursor);
        if (length == 1 && cursor[0] == '.') { cursor = end; continue; }
        if (length == 2 && cursor[0] == '.' && cursor[1] == '.') {
            current_entry = be32(r->fst + (size_t)current_entry * 12 + 4); cursor = end; continue;
        }
        uint32_t stop = be32(r->fst + (size_t)current_entry * 12 + 8), found = 0;
        for (uint32_t i = current_entry + 1; i < stop;) {
            const unsigned char *p = r->fst + (size_t)i * 12;
            uint32_t name = be32(p) & 0xffffff;
            const unsigned char *candidate = r->fst + (size_t)r->fst_count * 12 + name;
            if (strlen((const char *)candidate) == length && same_component(candidate, cursor, length)) { found = i; break; }
            i = p[0] ? be32(p + 8) : i + 1;
        }
        if (!found) return fail(r, "ディスク内に指定した項目がありません");
        current_entry = found; cursor = end;
    }
    return orre_disc_reader_entry(r, current_entry, file);
}
int orre_disc_reader_read_file(OrreDiscReader *r, uint32_t entry, uint64_t offset, void *destination, size_t size) {
    OrreDiscFile file;
    if (!orre_disc_reader_entry(r, entry, &file)) return 0;
    if (file.directory || offset > file.size || size > file.size - offset) return fail(r, "ディスク内ファイルの読み取り範囲外です");
    return orre_disc_reader_read(r, (uint64_t)file.offset + offset, destination, size);
}

static void write_be32(unsigned char *memory, size_t offset, uint32_t value) {
    memory[offset] = (unsigned char)(value >> 24);
    memory[offset + 1] = (unsigned char)(value >> 16);
    memory[offset + 2] = (unsigned char)(value >> 8);
    memory[offset + 3] = (unsigned char)value;
}
static int matches_disc_revision(const OrreDiscRevision *revision, const char game_id[7], const unsigned char digest[20]) {
    return revision && !memcmp(revision->game_id, game_id, sizeof(revision->game_id)) &&
        revision->disc_number == 0 && revision->revision == 0 &&
        revision->dol_size >= 256 && revision->dol_size <= LIMIT &&
        !memcmp(revision->dol_sha1, digest, sizeof(revision->dol_sha1));
}

int orre_disc_revision_is_pinned_xd(const OrreDiscRevision *revision) {
    /* chasem-dev/Pokemon-XD-Decomp 919b71308ac76bf788b5ad8b67c8f7830793eaf1
     * config/GXXE01/build.sha1 の main.dol。SHA-1は既存版の識別専用。 */
    static const unsigned char expected[20] = {
        0xff,0x9e,0x75,0x2e,0xad,0x99,0x14,0xaf,0x0b,0x36,
        0x3a,0xe6,0xc8,0x31,0xa3,0x4c,0xcc,0xe1,0x89,0xd2
    };
    return matches_disc_revision(revision, "GXXE01", expected);
}

int orre_disc_revision_is_pinned_colosseum(const OrreDiscRevision *revision) {
    /* chasem-dev/pkmn-colosseum c2684d5dfc059603c7cb4c0063a9c383b5de8111
     * config/GC6E01/build.sha1 の main.dol。 */
    static const unsigned char expected[20] = {
        0x87,0x0e,0x8b,0x96,0x93,0xca,0x78,0x07,0x82,0xd8,
        0x0f,0x22,0xa6,0xa4,0x57,0x2d,0x8b,0xa9,0x45,0x8f
    };
    return matches_disc_revision(revision, "GC6E01", expected);
}
int orre_disc_reader_revision(OrreDiscReader *r, OrreDiscRevision *revision) {
    if (!revision) return fail(r, "版の照合結果の出力先がありません");
    memset(revision, 0, sizeof(*revision));
    OrreDiscLayout layout;
    unsigned char header[0x440], dol[256];
    if (!orre_disc_reader_inspect(r, &layout) || !orre_disc_reader_read(r, 0, header, sizeof(header))) return 0;
    uint32_t offset = be32(header + 0x420);
    if (!orre_disc_reader_read(r, offset, dol, sizeof(dol))) return 0;
    uint64_t extent = sizeof(dol);
    for (int i = 0; i < 18; ++i) {
        uint32_t size = be32(dol + 0x90 + i * 4);
        if (size) {
            uint64_t end = (uint64_t)be32(dol + i * 4) + size;
            if (end > extent) extent = end;
        }
    }
    if (extent > LIMIT || offset > r->logical_size || extent > r->logical_size - offset)
        return fail(r, "版照合用DOLの連続範囲が実装上限またはディスク範囲を超えています");
    unsigned char *image = malloc((size_t)extent), digest[20];
    if (!image) return fail(r, "版照合用のメモリーを確保できませんでした");
    int success = orre_disc_reader_read(r, offset, image, (size_t)extent);
    if (success && !hash1(image, (size_t)extent, digest)) success = fail(r, "DOLのSHA-1を計算できませんでした");
    free(image);
    if (!success) return 0;
    memcpy(revision->game_id, header, 6);
    revision->disc_number = header[6]; revision->revision = header[7];
    revision->dol_size = extent;
    memcpy(revision->dol_sha1, digest, sizeof(digest));
    return 1;
}
int orre_disc_reader_load_mem1_with_map(OrreDiscReader *r, void *memory, size_t size,
                                      OrreDiscBoot *boot, OrreDiscDolMap *map) {
    const uint32_t base = UINT32_C(0x80000000), mem_size = UINT32_C(0x01800000);
    OrreDiscDolMap loaded = {0};
    if (map) memset(map, 0, sizeof(*map));
    if (!boot) return fail(r, "配置結果の出力先がありません");
    memset(boot, 0, sizeof(*boot));
    if (!memory || size != mem_size) return fail(r, "新規配置先には24MiBの読み書き可能な領域が必要です");
    unsigned char *bytes = memory;
    OrreDiscLayout layout;
    unsigned char header[0x440], dol[256];
    /* BSSが初期値を持つsdataと重なるDOLがあるため、ゼロ化はセクション配置より先に行う。 */
    memset(bytes, 0, size);
    if (!orre_disc_reader_inspect(r, &layout) || !orre_disc_reader_read(r, 0, header, sizeof(header))) goto failed;
    uint32_t dol_offset = be32(header + 0x420);
    if (!orre_disc_reader_read(r, dol_offset, dol, sizeof(dol))) goto failed;
    uint32_t high = base + 0x3100;
    for (int i = 0; i < 18; ++i) {
        uint32_t length = be32(dol + 0x90 + i * 4), address = be32(dol + 0x48 + i * 4);
        if (!length) continue;
        uint32_t offset = be32(dol + i * 4);
        if (!mem1(address, length) || address < base + 0x3100) { fail(r, "DOLの配置が起動情報の領域と重なるかMEM1の範囲外です"); goto failed; }
        if (!orre_disc_reader_read(r, (uint64_t)dol_offset + offset, bytes + (address - base), length)) goto failed;
        loaded.regions[loaded.count++] = (OrreDiscDolRegion){address, length};
        if (address + length > high) high = address + length;
    }
    uint32_t bss_address = be32(dol + 0xd8), bss_size = be32(dol + 0xdc);
    if (bss_size && (!mem1(bss_address, bss_size) || bss_address < base + 0x3100)) {
        fail(r, "DOLのBSS配置が起動情報の領域と重なるかMEM1の範囲外です"); goto failed;
    }
    if (bss_size) {
        loaded.regions[loaded.count++] = (OrreDiscDolRegion){bss_address, bss_size};
        if (bss_address + bss_size > high) high = bss_address + bss_size;
    }
    uint32_t arena_low = (high + 31) & ~UINT32_C(31), arena_high = UINT32_C(0x81700000);
    if (arena_low >= arena_high) { fail(r, "原作のMEM1配置では起動用アリーナを確保できません"); goto failed; }
    memcpy(bytes, header, 32);
    write_be32(bytes, 0x20, UINT32_C(0x0d15ea5e));
    write_be32(bytes, 0x24, 1);
    write_be32(bytes, 0x28, mem_size);
    write_be32(bytes, 0x2c, UINT32_C(0x10000005));
    write_be32(bytes, 0x30, arena_low);
    write_be32(bytes, 0x34, arena_high);
    write_be32(bytes, 0xf0, mem_size);
    write_be32(bytes, 0xf8, 162000000);
    write_be32(bytes, 0xfc, 486000000);
    bytes[0x30e0] = 0; bytes[0x30e1] = 6;
    boot->entry = layout.dol_entry; boot->arena_low = arena_low; boot->arena_high = arena_high;
    boot->loaded_bytes = layout.dol_bytes_read;
    if (map) *map = loaded;
    return 1;
failed:
    memset(bytes, 0, size);
    return 0;
}

int orre_disc_reader_load_mem1(OrreDiscReader *r, void *memory, size_t size, OrreDiscBoot *boot) {
    return orre_disc_reader_load_mem1_with_map(r, memory, size, boot, NULL);
}

int orre_disc_reader_self_test(char *message, size_t capacity) {
    /* 既知値は固定版Dolphin CC0 PRNGを別途C++実行した結果から取得した。 */
    const unsigned char golden[16] = {0x0c,0x2c,0xd8,0x5b,0x1d,0x7b,0x0a,0x4e,0xa3,0xe3,0xab,0x8a,0xd1,0x66,0x23,0x08};
    const unsigned char sha_abc[20] = {0xa9,0x99,0x3e,0x36,0x47,0x06,0x81,0x6a,0xba,0x3e,0x25,0x71,0x78,0x50,0xc2,0x6c,0x9c,0xd0,0xd8,0x9d};
    unsigned char seed[68] = {0}, out[128], digest[20];
    OrreDiscReader r = {0};
    for (int i = 0; i < 17; ++i) seed[i * 4 + 3] = (unsigned char)i;
    int passed = 0;
#define CHECK(x) do { if (!(x)) { snprintf(message, capacity, "RVZ読み取り基盤の自己検証に失敗しました（行%d）", __LINE__); return 0; } ++passed; } while (0)
    CHECK(hash1("abc", 3, digest) && memcmp(digest, sha_abc, 20) == 0);
    padding(seed, out, 16, 0); CHECK(memcmp(out, golden, 16) == 0);
    padding(seed, out, 8, 0x8003); CHECK(memcmp(out, golden + 3, 8) == 0);
    CHECK(unpack(&r, (const unsigned char *)"\0\0\0\3abc\0\0\0\2de", 13, out, 5, 0) && !memcmp(out, "abcde", 5));
    CHECK(!unpack(&r, (const unsigned char *)"\0\0\0\4abc", 7, out, 4, 0));
    CHECK(!unpack(&r, (const unsigned char *)"\0\0\0\0", 4, out, 4, 0));
    unsigned char compressed[] = {0x28,0xb5,0x2f,0xfd,0x20,0x03,0x19,0x00,0x00,'a','b','c'};
    CHECK(decompress(&r, compressed, sizeof(compressed), out, 3, 5) && !memcmp(out, "abc", 3));
    compressed[0] ^= 1; CHECK(!decompress(&r, compressed, sizeof(compressed), out, 3, 5));
    snprintf(message, capacity, "RVZ読み取り基盤：%d項目成功。実ディスク全体・ゲーム実行は別途未検証です。", passed);
    return 1;
#undef CHECK
}

#include "xd_japanese_fonts.h"
#include "guest_access.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { MinRawGlyphs = 4, BankHeader = 16, FontHeader = 8, EntryBytes = 8,
       MaxRead = 32 * 1024 * 1024, MaxMember = 4 * 1024 * 1024, MaxFontData = 64 * 1024 * 1024 };

typedef struct {
    OrreXdFontGlyph *glyphs[2];  /* indexed by character code */
    uint8_t *priority[2];
    size_t missing[2];
    size_t font_bytes;
} FontScan;

static unsigned be16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }

static size_t scan_bank(FontScan *scan, const uint8_t *bank, size_t length, int font) {
    if (length < BankHeader) return 0;
    size_t count = be16(bank);
    size_t entries_end = BankHeader + count * EntryBytes;
    size_t data = orre_read_be32(bank + 4);
    if (count < (font < 0 || font > 1 ? MinRawGlyphs : 1) || count > 20000 ||
        data < entries_end || data > length) return 0;

    size_t end = data;
    unsigned previous = 0;
    for (size_t i = 0; i < count; ++i) {
        const uint8_t *entry = bank + BankHeader + i * EntryBytes;
        const unsigned code = be16(entry);
        const unsigned w = entry[2], h = entry[3];
        const size_t offset = orre_read_be32(entry + 4) & 0xffffff;
        size_t bytes = ((w + 1) / 2) * h;
        if ((i && code <= previous) || w > 64 || h > 64 ||
            (w && !h) || offset > length - data || bytes > length - data - offset) return 0;
        if (data + offset + bytes > end) end = data + offset + bytes;
        previous = code;
    }

    for (size_t i = 0; i < count; ++i) {
        const uint8_t *entry = bank + BankHeader + i * EntryBytes;
        unsigned code = be16(entry);
        const unsigned w = entry[2], h = entry[3];
        size_t bytes = ((w + 1) / 2) * h;
        if (!bytes) continue;
        uint32_t word = orre_read_be32(entry + 4);
        for (int f = 0; f < 2; ++f) {
            // Prefer a bank explicitly tagged for this font. A validated bare bank can supply a missing glyph.
            unsigned rank = f == font ? 3 : font < 0 ? 2 : 1;
            if (!scan->priority[f][code] || scan->priority[f][code] > rank + 1) continue;
            OrreXdFontGlyph *glyph = &scan->glyphs[f][code];
            if (glyph->bitmap && scan->priority[f][code] == rank + 1) continue;
            uint8_t *bitmap = malloc(bytes);
            if (!bitmap) continue;
            memcpy(bitmap, bank + data + (word & 0xffffff), bytes);
            if (!glyph->bitmap) --scan->missing[f];
            free((void *)glyph->bitmap);
            *glyph = (OrreXdFontGlyph){(uint16_t)code, (uint8_t)w, (uint8_t)h, (int8_t)(word >> 24), bitmap, bytes};
            scan->priority[f][code] = (uint8_t)(rank + 1);
        }
    }
    return end;
}

static void scan_dol(FontScan *scan, OrreDiscReader *reader) {
    uint8_t offset[4], header[0x100];
    if (!orre_disc_reader_read(reader, 0x420, offset, sizeof offset)) return;
    const uint64_t dol = orre_read_be32(offset);
    if (!orre_disc_reader_read(reader, dol, header, sizeof header)) return;
    for (unsigned section = 7; section < 18; ++section) {
        size_t size = orre_read_be32(header + 0x90 + section * 4);
        if (size < BankHeader || size > MaxRead) continue;
        uint8_t *bytes = malloc(size);
        if (!bytes) continue;
        if (orre_disc_reader_read(reader, dol + orre_read_be32(header + section * 4), bytes, size)) {
            for (size_t at = 0; at <= size - BankHeader; at += 4) {
                const uint8_t *p = bytes + at;
                const size_t remaining = size - at;
                int id = (int)be16(p);
                size_t next = remaining >= FontHeader ? orre_read_be32(p + 4) : 0;
                if (remaining >= FontHeader + BankHeader && id != UINT16_MAX && p[2] && p[2] <= 64 && p[3] && p[3] <= 64 &&
                    (!next || (next >= FontHeader + BankHeader && next <= remaining))) {
                    size_t used = scan_bank(scan, p + FontHeader, (next ? next : remaining) - FontHeader, id);
                    if (used) { at += FontHeader + be16(p + FontHeader) * EntryBytes + BankHeader - 4; continue; }
                }
                size_t used = scan_bank(scan, p, remaining, -1);
                if (used) at += be16(p) * EntryBytes + BankHeader - 4;
            }
        }
        free(bytes);
    }
}

static int uncompress_font(const uint8_t *in, size_t size, uint8_t *out, size_t want) {
    if (size < 16 || memcmp(in, "LZSS", 4) || orre_read_be32(in + 4) != want) return 0;
    uint8_t ring[4096] = {0};
    size_t at = 16, written = 0;
    unsigned head = 0xfee;
    while (written < want && at < size) {
        unsigned flags = in[at++];
        for (unsigned bit = 1; bit <= 128 && written < want; bit <<= 1) {
            if (at == size) return 0;
            if (flags & bit) {
                ring[head] = out[written++] = in[at++];
                head = (head + 1) & 4095;
            } else {
                if (size - at < 2) return 0;
                unsigned lo = in[at++], hi = in[at++];
                unsigned start = lo | (hi & 0xf0) << 4, copy = (hi & 15) + 3;
                if (copy > want - written) return 0;
                while (copy--) {
                    ring[head] = out[written++] = ring[start++ & 4095];
                    head = (head + 1) & 4095;
                }
            }
        }
    }
    return written == want;
}

static void scan_member(FontScan *scan, const uint8_t *data, size_t size) {
    int found = 0;
    for (size_t offset = 0; size - offset >= FontHeader + BankHeader;) {
        const uint8_t *block = data + offset;
        unsigned id = be16(block);
        size_t next = orre_read_be32(block + 4);
        if (id == UINT16_MAX || !block[2] || !block[3] || block[2] > 64 || block[3] > 64 ||
            (next && (next < FontHeader + BankHeader || next > size - offset))) break;
        if (!scan_bank(scan, block + FontHeader, (next ? next : size - offset) - FontHeader, (int)id)) break;
        found = 1;
        if (!next) break;
        offset += next;
    }
    if (!found) scan_bank(scan, data, size, -1);
}

static void scan_fsys(FontScan *scan, OrreDiscReader *reader, const OrreDiscFile *file) {
    uint8_t header[0x40], pointer[4];
    if (!orre_disc_reader_read_file(reader, file->entry, 0, header, sizeof header) || memcmp(header, "FSYS", 4)) return;
    size_t count = orre_read_be32(header + 0x0c);
    if (!count || count > 8192 ||
        !orre_disc_reader_read_file(reader, file->entry, orre_read_be32(header + 0x18), pointer, sizeof pointer)) return;
    uint8_t *table = malloc(4 * count);
    if (!table) return;
    if (orre_disc_reader_read_file(reader, file->entry, orre_read_be32(pointer), table, 4 * count)) {
        for (size_t i = 0; i < count && scan->font_bytes < MaxFontData; ++i) {
            uint8_t entry[0x28];
            if (!orre_disc_reader_read_file(reader, file->entry, orre_read_be32(table + i * 4), entry, sizeof entry) ||
                orre_read_be32(entry + 0x20) != 6) continue;
            const size_t size = orre_read_be32(entry + 8);
            const int compressed = (orre_read_be32(entry + 0x0c) >> 31) != 0;
            const size_t stored = compressed ? orre_read_be32(entry + 0x14) : size;
            if (!stored || !size || stored > MaxMember || size > MaxMember || size > MaxFontData - scan->font_bytes) continue;
            scan->font_bytes += size;
            uint8_t *raw = malloc(stored);
            if (!raw) continue;
            if (orre_disc_reader_read_file(reader, file->entry, orre_read_be32(entry + 4), raw, stored)) {
                uint8_t *font = compressed ? malloc(size) : raw;
                if (font && (!compressed || uncompress_font(raw, stored, font, size))) scan_member(scan, font, size);
                if (compressed) free(font);
            }
            free(raw);
        }
    }
    free(table);
}

int orre_xd_japanese_fonts_read(OrreDiscReader *reader, const uint16_t *codes[2],
                               const size_t counts[2], OrreXdJapaneseFonts *out) {
    OrreDiscLayout layout;
    if (!out || !reader || !orre_disc_reader_inspect(reader, &layout) || strcmp(layout.game_id, "GC6J01")) return 0;
    FontScan scan = {0};
    int result = 0;
    for (unsigned f = 0; f < 2; ++f) {
        scan.glyphs[f] = calloc(65536, sizeof *scan.glyphs[f]);
        scan.priority[f] = calloc(65536, 1);
        if (!scan.glyphs[f] || !scan.priority[f]) goto done;
        for (size_t i = 0; i < counts[f]; ++i) {
            if (codes[f][i] == 0x20 || scan.priority[f][codes[f][i]]) continue;
            scan.priority[f][codes[f][i]] = 1;
            ++scan.missing[f];
        }
        out->wanted[f] = scan.missing[f];
    }
    scan_dol(&scan, reader);
    for (unsigned pass = 0; pass < 2; ++pass) {
        for (unsigned i = 1; i < layout.fst_entries && scan.font_bytes < MaxFontData; ++i) {
            OrreDiscFile file;
            const char *name = orre_disc_reader_entry_name(reader, i);
            if (!name || !orre_disc_reader_entry(reader, i, &file) || file.directory) continue;
            size_t n = strlen(name);
            if (n < 5 || strcasecmp(name + n - 5, ".fsys")) continue;
            int priority = strstr(name, "font") || strstr(name, "common");
            if (priority == (pass == 0)) scan_fsys(&scan, reader, &file);
        }
    }
    for (unsigned f = 0; f < 2; ++f) {
        const size_t found = out->wanted[f] - scan.missing[f];
        if (!found) continue;
        OrreXdFontGlyph *items = malloc(found * sizeof *items);
        uint16_t *keys = malloc(found * sizeof *keys);
        if (!items || !keys) { free(items); free(keys); continue; }
        size_t at = 0;
        for (unsigned code = 0; code < 65536; ++code) {
            if (!scan.glyphs[f][code].bitmap) continue;
            keys[at] = (uint16_t)code;
            items[at++] = scan.glyphs[f][code];
        }
        const OrreXdFontCell cell = {(uint16_t)f, 16, 16}; // A supplemental bank uses the already-open XD cell.
        if (orre_xd_font_bank_build(cell, keys, at, items, at, &out->bank[f]) == ORRE_XD_FONT_BANK_OK) {
            out->found[f] = at;
            result = 1;
        }
        free(items);
        free(keys);
    }
done:
    for (unsigned f = 0; f < 2; ++f) {
        if (scan.glyphs[f])
            for (unsigned code = 0; code < 65536; ++code) free((void *)scan.glyphs[f][code].bitmap);
        free(scan.glyphs[f]);
        free(scan.priority[f]);
    }
    return result;
}

void orre_xd_japanese_fonts_free(OrreXdJapaneseFonts *fonts) {
    for (unsigned f = 0; f < 2; ++f) free(fonts->bank[f].bytes);
    *fonts = (OrreXdJapaneseFonts){0};
}

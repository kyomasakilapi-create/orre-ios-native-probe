#include "xd_japanese_fonts.h"
#include "guest_access.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { MinRawGlyphs = 4, BankHeader = 16, FontHeader = 8, EntryBytes = 8,
       MaxRead = 32 * 1024 * 1024, MaxMember = 4 * 1024 * 1024, MaxSharedRel = 16 * 1024 * 1024, MaxFontData = 64 * 1024 * 1024 };

typedef struct {
    OrreXdFontGlyph *glyphs[2];  /* indexed by character code */
    uint8_t *priority[2];
    uint32_t *origin[2], valid_banks;
    OrreXdJapaneseFonts *out;
    size_t missing[2];
    size_t font_bytes;
    int named_shared_rel;
    int explicit_location;
    int all_glyphs;
} FontScan;

static unsigned be16(const uint8_t *p) { return (unsigned)p[0] << 8 | p[1]; }

static int spacing_entry(const uint8_t *entry) {
    const unsigned code = be16(entry);
    return code == 0x20 || code == 0x3000 || (!entry[2] && entry[3] <= 64);
}

static void record_bank(FontScan *scan, OrreXdFontSource source) {
    OrreXdJapaneseFonts *out = scan->out;
    if (out->source_count < OrreXdFontSourceCapacity) {
        out->sources[out->source_count++] = source;
        return;
    }
    ++out->sources_omitted;
    if (source.rejection || !scan->all_glyphs) return;
    // Rejected heuristic candidates must not hide validated font headers.
    for (size_t i = out->source_count; i > 0; --i) {
        if (out->sources[i - 1].rejection) {
            out->sources[i - 1] = source;
            break;
        }
    }
}

static int skip_entry(const FontScan *scan, const uint8_t *entry) {
    if (spacing_entry(entry)) return 1;
    if (!scan->all_glyphs) return 0;
    const unsigned code = be16(entry);
    return !entry[2] || !entry[3] || !code || code == 0xffff || (code >= 0xd800 && code <= 0xdfff);
}

static size_t scan_bank(FontScan *scan, const uint8_t *bank, size_t length, OrreXdFontSource source) {
    const int font = source.bank;
    if (length < BankHeader) return 0;
    size_t count = be16(bank);
    size_t entries_end = BankHeader + count * EntryBytes;
    size_t data = orre_read_be32(bank + 4);
    if (count < (font < 0 || font > 1 ? (scan->all_glyphs ? 64 : MinRawGlyphs) : 1) || count > 20000 ||
        data < entries_end || data > length) return 0;

    size_t end = data;
    unsigned previous = 0;
    size_t validated = 0;
    source.entries = (uint32_t)count;
    source.first_code = (uint16_t)be16(bank + BankHeader);
    source.format = (uint16_t)be16(bank + 2);
    for (size_t i = 0; i < count; ++i) {
        const uint8_t *entry = bank + BankHeader + i * EntryBytes;
        const unsigned code = be16(entry);
        const unsigned w = entry[2], h = entry[3];
        const size_t offset = orre_read_be32(entry + 4) & 0xffffff;
        if (skip_entry(scan, entry)) {
            ++source.blank;
            continue;
        }
        const size_t bytes = ((w + 1) / 2) * h;
        if (validated && code <= previous) source.rejection = OrreXdFontBankOrder;
        else if (!w || !h || (!scan->all_glyphs && (w > 64 || h > 64))) source.rejection = OrreXdFontBankDimensions;
        else if (offset > length - data || bytes > length - data - offset)
            source.rejection = OrreXdFontBankBounds;
        if (source.rejection) {
            // Require corroborating entries when the surrounding data is being searched heuristically.
            if (scan->explicit_location || validated >= MinRawGlyphs || (source.blank && count >= 128))
                record_bank(scan, source);
            return 0;
        }
        if (data + offset + bytes > end) end = data + offset + bytes;
        previous = code;
        ++validated;
    }

    if (!validated || (scan->all_glyphs && font < 0 && validated < 64)) {
        if (source.blank && font >= 0) {
            source.rejection = OrreXdFontBankDimensions;
            record_bank(scan, source);
        }
        return 0;
    }
    if (source.bank >= 0 && source.bank <= 1) scan->out->registered_entries[source.bank] += count;
    source.id = ++scan->valid_banks;
    int used = 0;
    for (size_t i = 0; i < count; ++i) {
        const uint8_t *entry = bank + BankHeader + i * EntryBytes;
        if (skip_entry(scan, entry)) continue;
        unsigned code = be16(entry);
        const unsigned w = entry[2], h = entry[3];
        size_t bytes = ((w + 1) / 2) * h;
        if (!bytes) continue;
        uint32_t word = orre_read_be32(entry + 4);
        for (int f = 0; f < 2; ++f) {
            if (scan->all_glyphs && font >= 0 && font <= 1 && f != font) continue;
            // Prefer a bank explicitly tagged for this font. A validated bare bank can supply a missing glyph.
            unsigned rank = f == font ? (scan->explicit_location ? 5 : 3) : font < 0 ? 2 : 1;
            if (scan->all_glyphs && !scan->priority[f][code]) {
                scan->priority[f][code] = 1;
                ++scan->missing[f];
                ++scan->out->wanted[f];
            }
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
            scan->origin[f][code] = source.id;
            used = 1;
        }
    }
    if (used || source.blank || count >= 128) record_bank(scan, source);
    return end;
}

static void scan_section(FontScan *scan, const uint8_t *bytes, size_t size, OrreXdFontSource source) {
    if (size < BankHeader) return;
    for (size_t at = 0; at <= size - BankHeader; at += 4) {
        const uint8_t *p = bytes + at;
        const size_t remaining = size - at;
        int id = (int)be16(p);
        size_t next = orre_read_be32(p + 4);
        source.offset = (uint32_t)at;
        source.bank = id;
        source.cell_width = p[2];
        source.cell_height = p[3];
        if (remaining >= FontHeader + BankHeader && id != UINT16_MAX &&
            p[2] && p[3] && (scan->all_glyphs ? id <= 3 : (p[2] <= 64 && p[3] <= 64)) &&
            (!next || (next >= FontHeader + BankHeader && next <= remaining))) {
            if (scan_bank(scan, p + FontHeader, (next ? next : remaining) - FontHeader, source)) {
                at += FontHeader + be16(p + FontHeader) * EntryBytes + BankHeader - 4;
                continue;
            }
        }
        source.bank = -1;
        source.cell_width = source.cell_height = 0;
        if (scan_bank(scan, p, remaining, source))
            at += be16(p) * EntryBytes + BankHeader - 4;
    }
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
        if (orre_disc_reader_read(reader, dol + orre_read_be32(header + section * 4), bytes, size))
            scan_section(scan, bytes, size, (OrreXdFontSource){.file = "main.dol", .member = -1, .section = (int)section});
        free(bytes);
    }
}

static void scan_rel(FontScan *scan, const uint8_t *data, size_t size, OrreXdFontSource source) {
    if (size < 0x40 || !orre_read_be32(data)) return;
    unsigned version = orre_read_be32(data + 0x1c);
    size_t count = orre_read_be32(data + 0x0c);
    size_t table = orre_read_be32(data + 0x10);
    if (!version || version > 3 || !count || count > 255 || table < 0x40 ||
        table > size || count > (size - table) / 8) return;
    for (size_t i = 0; i < count; ++i) {
        const uint8_t *entry = data + table + i * 8;
        const size_t offset = orre_read_be32(entry) & ~3u;
        const size_t length = orre_read_be32(entry + 4);
        if (offset && (offset < table + count * 8 || offset > size || length > size - offset)) return;
    }
    for (size_t i = 0; i < count; ++i) {
        const uint8_t *entry = data + table + i * 8;
        const size_t offset = orre_read_be32(entry);
        const size_t length = orre_read_be32(entry + 4);
        if (!offset || (offset & 1) || !length) continue;
        source.section = (int)i;
        scan_section(scan, data + (offset & ~3u), length, source);
    }
}

int orre_xd_fsys_lzss(const uint8_t *in, size_t size, uint8_t *out, size_t want) {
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
                while (copy-- && written < want) {
                    ring[head] = out[written++] = ring[start++ & 4095];
                    head = (head + 1) & 4095;
                }
            }
        }
    }
    return written == want;
}

static void scan_member(FontScan *scan, const uint8_t *data, size_t size, OrreXdFontSource source) {
    int found = 0;
    for (size_t offset = 0; size - offset >= FontHeader + BankHeader;) {
        const uint8_t *block = data + offset;
        unsigned id = be16(block);
        size_t next = orre_read_be32(block + 4);
        if (id == UINT16_MAX || !block[2] || !block[3] ||
            (scan->all_glyphs ? id > 3 : (block[2] > 64 || block[3] > 64)) ||
            (next && (next < FontHeader + BankHeader || next > size - offset))) break;
        source.offset = (uint32_t)offset;
        source.bank = (int)id;
        source.cell_width = block[2];
        source.cell_height = block[3];
        if (!scan_bank(scan, block + FontHeader, (next ? next : size - offset) - FontHeader, source)) break;
        found = 1;
        if (!next) break;
        offset += next;
    }
    if (!found) scan_section(scan, data, size, source);
}

static int shared_rel_member(OrreDiscReader *reader, const OrreDiscFile *file, const uint8_t *entry) {
    const uint32_t offset = orre_read_be32(entry + 0x24);
    char name[12] = {0};
    return offset && offset <= file->size && sizeof name <= file->size - offset &&
        orre_disc_reader_read_file(reader, file->entry, offset, name, sizeof name) &&
        memchr(name, 0, sizeof name) && (!strcasecmp(name, "common_rel") || !strcasecmp(name, "common.rel"));
}

static uint8_t *read_member(FontScan *scan, OrreDiscReader *reader, const OrreDiscFile *file,
                            const uint8_t *entry, size_t limit, size_t *out_size) {
    const size_t size = orre_read_be32(entry + 8);
    const int compressed = (orre_read_be32(entry + 0x0c) >> 31) != 0;
    const size_t stored = compressed ? orre_read_be32(entry + 0x14) : size;
    if (!stored || !size || stored > limit || size > limit || size > MaxFontData - scan->font_bytes) return NULL;
    scan->font_bytes += size;
    uint8_t *raw = malloc(stored);
    if (!raw) return NULL;
    if (!orre_disc_reader_read_file(reader, file->entry, orre_read_be32(entry + 4), raw, stored)) {
        free(raw);
        return NULL;
    }
    if (compressed) {
        uint8_t *font = malloc(size);
        const int ok = font && orre_xd_fsys_lzss(raw, stored, font, size);
        free(raw);
        if (!ok) { free(font); return NULL; }
        raw = font;
    }
    *out_size = size;
    return raw;
}

static void scan_fsys(FontScan *scan, OrreDiscReader *reader, const OrreDiscFile *file, const char *name) {
    uint8_t header[0x40], pointer[4];
    if (!orre_disc_reader_read_file(reader, file->entry, 0, header, sizeof header) || memcmp(header, "FSYS", 4)) return;
    size_t count = orre_read_be32(header + 0x0c);
    if (!count || count > 8192 ||
        !orre_disc_reader_read_file(reader, file->entry, orre_read_be32(header + 0x18), pointer, sizeof pointer)) return;
    uint8_t *table = malloc(4 * count);
    if (!table) return;
    if (orre_disc_reader_read_file(reader, file->entry, orre_read_be32(pointer), table, 4 * count)) {
        const int common = !strcasecmp(name, "common.fsys");
        size_t rel_index = 0;
        if (common) {
            for (size_t i = 0; i < count; ++i) {
                uint8_t entry[0x28];
                if (orre_disc_reader_read_file(reader, file->entry, orre_read_be32(table + i * 4), entry, sizeof entry) &&
                    shared_rel_member(reader, file, entry)) {
                    rel_index = i;
                    scan->named_shared_rel = 1;
                    break;
                }
            }
        }
        for (size_t pass = 0; pass < count + (unsigned)common && scan->font_bytes < MaxFontData; ++pass) {
            const size_t i = common && !pass ? rel_index : pass - (unsigned)common;
            if (common && pass && i == rel_index) continue;
            uint8_t entry[0x28];
            if (!orre_disc_reader_read_file(reader, file->entry, orre_read_be32(table + i * 4), entry, sizeof entry)) continue;
            const int direct = orre_read_be32(entry + 0x20) == 6;
            // The shared font in Colosseum is registered from a resource inside common_rel.
            const int shared_rel = common && i == rel_index;
            if (!direct && !shared_rel) continue;
            size_t size;
            uint8_t *font = read_member(scan, reader, file, entry, shared_rel ? MaxSharedRel : MaxMember, &size);
            if (!font) continue;
            OrreXdFontSource source = {.member = (int)i, .section = -1, .entry = file->entry};
            strncpy(source.file, name, sizeof source.file - 1);
            if (shared_rel) {
                scan->out->shared_rel_member = (int)i;
                scan->out->shared_rel_named = scan->named_shared_rel;
                scan_rel(scan, font, size, source);
            }
            if (direct) scan_member(scan, font, size, source);
            free(font);
        }
    }
    free(table);
}

static uint8_t *read_location(FontScan *scan, OrreDiscReader *reader, const OrreDiscLayout *layout,
                              const OrreXdFontLocation *location, OrreXdFontSource *source, size_t *size) {
    *source = location->source;
    if (!strcmp(source->file, "main.dol")) {
        uint8_t offset[4], header[0x100];
        if (source->member != -1 || source->section < 7 || source->section > 17 ||
            !orre_disc_reader_read(reader, 0x420, offset, sizeof offset)) return NULL;
        const uint64_t dol = orre_read_be32(offset);
        if (!orre_disc_reader_read(reader, dol, header, sizeof header)) return NULL;
        const unsigned section = (unsigned)source->section;
        *size = orre_read_be32(header + 0x90 + section * 4);
        if (*size < FontHeader + BankHeader || *size > MaxRead || *size > MaxFontData - scan->font_bytes) return NULL;
        scan->font_bytes += *size;
        uint8_t *bytes = malloc(*size);
        if (bytes && !orre_disc_reader_read(reader, dol + orre_read_be32(header + section * 4), bytes, *size)) {
            free(bytes);
            bytes = NULL;
        }
        return bytes;
    }
    if (source->member < 0) return NULL;
    for (unsigned i = 1; i < layout->fst_entries; ++i) {
        const char *name = orre_disc_reader_entry_name(reader, i);
        OrreDiscFile file;
        if (!name || strcmp(name, source->file) || !orre_disc_reader_entry(reader, i, &file) || file.directory) continue;
        if (source->entry && source->entry != i) continue;
        uint8_t header[0x40], pointer[4], entry[0x28];
        if (!orre_disc_reader_read_file(reader, i, 0, header, sizeof header) || memcmp(header, "FSYS", 4) ||
            (unsigned)source->member >= orre_read_be32(header + 0x0c) || source->member >= 8192 ||
            !orre_disc_reader_read_file(reader, i, orre_read_be32(header + 0x18), pointer, sizeof pointer)) return NULL;
        const uint64_t table = orre_read_be32(pointer);
        if (table + (unsigned)source->member * 4 + 4 > file.size ||
            !orre_disc_reader_read_file(reader, i, table + (unsigned)source->member * 4, pointer, sizeof pointer) ||
            !orre_disc_reader_read_file(reader, i, orre_read_be32(pointer), entry, sizeof entry) ||
            orre_read_be32(entry + 0x20) != location->resource) return NULL;
        source->entry = i;
        return read_member(scan, reader, &file, entry, MaxSharedRel, size);
    }
    return NULL;
}

static void scan_locations(FontScan *scan, OrreDiscReader *reader, const OrreDiscLayout *layout,
                           const OrreXdFontLocation *locations, size_t count) {
    scan->out->locations_expected = count;
    scan->explicit_location = 1;
    for (size_t i = 0; i < count; ++i) {
        size_t size;
        OrreXdFontSource source;
        uint8_t *bytes = read_location(scan, reader, layout, &locations[i], &source, &size);
        if (!bytes) continue;
        const uint8_t *part = bytes;
        if (source.member >= 0 && source.section >= 0) {
            size_t table = size >= 0x40 ? orre_read_be32(bytes + 0x10) : size;
            size_t section = (unsigned)source.section;
            if (table < 0x40 || table > size || section >= (size - table) / 8 ||
                section >= orre_read_be32(bytes + 0x0c)) {
                free(bytes);
                continue;
            }
            const size_t at = orre_read_be32(bytes + table + section * 8) & ~3u;
            const size_t length = orre_read_be32(bytes + table + section * 8 + 4);
            if (!at || at > size || length > size - at) {
                free(bytes);
                continue;
            }
            part += at;
            size = length;
        }
        size_t at = source.offset;
        if (at <= size && size - at >= FontHeader + BankHeader && be16(part + at) == (unsigned)source.bank &&
            be16(part + at + FontHeader) == locations[i].glyphs &&
            scan_bank(scan, part + at + FontHeader, size - at - FontHeader, source))
            ++scan->out->locations_validated;
        free(bytes);
    }
    scan->explicit_location = 0;
}

int orre_xd_japanese_fonts_read_locations(OrreDiscReader *reader, const uint16_t *codes[2],
    const size_t counts[2], const OrreXdFontLocation *locations, size_t count, OrreXdJapaneseFonts *out) {
    OrreDiscLayout layout;
    if (!out || !reader || !orre_disc_reader_inspect(reader, &layout) || (strcmp(layout.game_id, "GC6J01") && strcmp(layout.game_id, "GXXJ01"))) return 0;
    out->shared_rel_member = -1;
    FontScan scan = {.out = out, .all_glyphs = !codes && !strcmp(layout.game_id, "GXXJ01")};
    int result = 0;
    uint8_t *slots = NULL;
    for (unsigned f = 0; f < 2; ++f) {
        scan.glyphs[f] = calloc(65536, sizeof *scan.glyphs[f]);
        scan.priority[f] = calloc(65536, 1);
        scan.origin[f] = calloc(65536, sizeof *scan.origin[f]);
        if (!scan.glyphs[f] || !scan.priority[f] || !scan.origin[f]) goto done;
        for (size_t i = 0; codes && i < counts[f]; ++i) {
            if (codes[f][i] == 0x20 || codes[f][i] == 0x3000 || scan.priority[f][codes[f][i]]) continue;
            scan.priority[f][codes[f][i]] = 1;
            ++scan.missing[f];
        }
        out->wanted[f] = scan.missing[f];
    }
    if (locations && count <= OrreXdFontSourceCapacity) scan_locations(&scan, reader, &layout, locations, count);
    // An invalid hint must leave the existing on-device discovery available.
    scan.font_bytes = 0;
    scan_dol(&scan, reader);
    for (unsigned pass = 0; pass < 3; ++pass) {
        for (unsigned i = 1; i < layout.fst_entries && scan.font_bytes < MaxFontData; ++i) {
            OrreDiscFile file;
            const char *name = orre_disc_reader_entry_name(reader, i);
            if (!name || !orre_disc_reader_entry(reader, i, &file) || file.directory) continue;
            size_t n = strlen(name);
            if (n < 5 || strcasecmp(name + n - 5, ".fsys")) continue;
            unsigned priority = !strcasecmp(name, "common.fsys") ? 0 :
                (strstr(name, "font") || strstr(name, "common") ? 1 : 2);
            if (priority == pass) scan_fsys(&scan, reader, &file, name);
        }
    }
    // Each ID is independent of the bounded list of diagnostic headers.
    // Bit 7 records a winning bank and the low bits record its diagnostic position, if retained.
    slots = calloc((size_t)scan.valid_banks + 1, 1);
    if (slots) {
        for (size_t i = 0; i < out->source_count; ++i)
            if (out->sources[i].id) slots[out->sources[i].id] = (uint8_t)(i + 1);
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
            for (size_t i = 0; i < at; ++i) {
                const unsigned origin = scan.origin[f][keys[i]];
                const unsigned slot = slots ? slots[origin] & 0x7f : 0;
                if (slots && !(slots[origin] & 0x80)) {
                    ++out->adopted_sources;
                    slots[origin] |= 0x80;
                }
                if (slot) ++out->sources[slot - 1].used[f];
                else ++out->untracked[f];
            }
            result = 1;
        }
        free(items);
        free(keys);
    }
done:
    free(slots);
    for (unsigned f = 0; f < 2; ++f) {
        const size_t missing = out->wanted[f] - out->found[f];
        if (missing && scan.priority[f]) {
            out->missing_codes[f] = malloc(missing * sizeof *out->missing_codes[f]);
            if (out->missing_codes[f]) {
                for (unsigned code = 0; code < 65536; ++code) {
                    if (!scan.priority[f][code] || (out->found[f] && scan.glyphs[f][code].bitmap)) continue;
                    out->missing_codes[f][out->missing_count[f]++] = (uint16_t)code;
                }
            }
        }
        if (scan.glyphs[f])
            for (unsigned code = 0; code < 65536; ++code) free((void *)scan.glyphs[f][code].bitmap);
        free(scan.glyphs[f]);
        free(scan.priority[f]);
        free(scan.origin[f]);
    }
    return result;
}

int orre_xd_japanese_fonts_read(OrreDiscReader *reader, const uint16_t *codes[2],
                               const size_t counts[2], OrreXdJapaneseFonts *out) {
    return orre_xd_japanese_fonts_read_locations(reader, codes, counts, NULL, 0, out);
}

void orre_xd_japanese_fonts_free(OrreXdJapaneseFonts *fonts) {
    for (unsigned f = 0; f < 2; ++f) {
        free(fonts->bank[f].bytes);
        free(fonts->missing_codes[f]);
    }
    *fonts = (OrreXdJapaneseFonts){0};
}

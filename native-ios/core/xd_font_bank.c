#include "xd_font_bank.h"
#include "guest_access.h"
#include <stdlib.h>
#include <string.h>

enum { FontHeaderSize = 8, BankHeaderSize = 16, EntrySize = 8, BankLimit = 16 * 1024 * 1024 };

static int drawable_code(uint16_t codepoint) {
    return codepoint != 0 && codepoint != UINT16_MAX && (codepoint < 0xd800 || codepoint > 0xdfff);
}

static int compare_codes(const void *left, const void *right) {
    return (int)*(const uint16_t *)left - (int)*(const uint16_t *)right;
}

static void write_be16(unsigned char *dest, uint16_t value) {
    dest[0] = (unsigned char)(value >> 8);
    dest[1] = (unsigned char)value;
}

static size_t align_up(size_t bytes, size_t alignment) {
    return (bytes + alignment - 1) & ~(alignment - 1);
}

static OrreXdFontBankResult build_ordered(OrreXdFontCell cell, const uint16_t *codes,
    size_t count, const OrreXdFontGlyph *glyphs, size_t glyph_count, OrreXdFontBank *output) {
    const size_t data_offset = BankHeaderSize + count * EntrySize;
    size_t size = FontHeaderSize + data_offset;
    size_t source = 0;
    for (size_t i = 0; i < count; ++i) {
        if (!drawable_code(codes[i])) return ORRE_XD_FONT_BANK_INVALID;
        if (i && codes[i - 1] == codes[i]) return ORRE_XD_FONT_BANK_DUPLICATE;
        while (source < glyph_count && glyphs[source].codepoint < codes[i]) ++source;
        if (source == glyph_count || glyphs[source].codepoint != codes[i]) return ORRE_XD_FONT_BANK_MISSING;
        const size_t padded = align_up(glyphs[source].bitmap_size, 4);
        if (padded > BankLimit - size) return ORRE_XD_FONT_BANK_LIMIT;
        size += padded;
    }

    size = align_up(size, 32);
    unsigned char *bytes = calloc(1, size);
    if (!bytes) return ORRE_XD_FONT_BANK_NO_MEMORY;
    write_be16(bytes, cell.id);
    bytes[2] = cell.width;
    bytes[3] = cell.height;
    unsigned char *bank = bytes + FontHeaderSize;
    write_be16(bank, (uint16_t)count);
    orre_write_be32(bank + 4, (uint32_t)data_offset);

    // 並びと存在は上で確認済み。24ビットの相対位置は16 MiBの出力上限に収まる。
    source = 0;
    size_t bitmap_offset = 0;
    for (size_t i = 0; i < count; ++i) {
        while (glyphs[source].codepoint < codes[i]) ++source;
        const OrreXdFontGlyph *glyph = &glyphs[source];
        unsigned char *entry = bank + BankHeaderSize + i * EntrySize;
        write_be16(entry, glyph->codepoint);
        entry[2] = glyph->width;
        entry[3] = glyph->height;
        orre_write_be32(entry + 4, (uint32_t)(uint8_t)glyph->y_offset << 24 | (uint32_t)bitmap_offset);
        memcpy(bank + data_offset + bitmap_offset, glyph->bitmap, glyph->bitmap_size);
        bitmap_offset += align_up(glyph->bitmap_size, 4);
    }
    *output = (OrreXdFontBank){bytes, size};
    return ORRE_XD_FONT_BANK_OK;
}

OrreXdFontBankResult orre_xd_font_bank_build(OrreXdFontCell cell, const uint16_t *required,
    size_t required_count, const OrreXdFontGlyph *glyphs, size_t glyph_count, OrreXdFontBank *output) {
    if (!output || output->bytes || output->size || cell.id == UINT16_MAX || !cell.width || !cell.height ||
        !required || !required_count || (!glyphs && glyph_count)) return ORRE_XD_FONT_BANK_INVALID;
    if (required_count > UINT16_MAX || glyph_count > UINT16_MAX) return ORRE_XD_FONT_BANK_LIMIT;
    for (size_t i = 0; i < glyph_count; ++i) {
        const OrreXdFontGlyph *glyph = &glyphs[i];
        const size_t packed = ((glyph->width + 1u) / 2u) * glyph->height;
        if (!drawable_code(glyph->codepoint) || !packed || !glyph->bitmap || glyph->bitmap_size != packed)
            return ORRE_XD_FONT_BANK_INVALID;
        if (i && glyphs[i - 1].codepoint == glyph->codepoint) return ORRE_XD_FONT_BANK_DUPLICATE;
        if (i && glyphs[i - 1].codepoint > glyph->codepoint) return ORRE_XD_FONT_BANK_INVALID;
    }

    uint16_t *codes = malloc(required_count * sizeof(*codes));
    if (!codes) return ORRE_XD_FONT_BANK_NO_MEMORY;
    memcpy(codes, required, required_count * sizeof(*codes));
    qsort(codes, required_count, sizeof(*codes), compare_codes);
    const OrreXdFontBankResult result = build_ordered(cell, codes, required_count, glyphs, glyph_count, output);
    free(codes);
    return result;
}

static uint16_t read_be16(const uint8_t *bytes) {
    return (uint16_t)((uint16_t)bytes[0] << 8 | bytes[1]);
}

int orre_xd_font_bank_advance(const OrreXdFontBank *font, unsigned code) {
    if (!font || !font->bytes || font->size < FontHeaderSize + BankHeaderSize || code > UINT16_MAX) return -1;
    const uint8_t *bank = font->bytes + FontHeaderSize;
    if (code == 0x20 || code == 0x3000) {
        const int cell = font->bytes[2];
        return cell ? (code == 0x20 ? cell / 2 : cell) : -1;
    }
    size_t lo = 0, hi = read_be16(bank);
    if (hi > (font->size - FontHeaderSize - BankHeaderSize) / EntrySize) return -1;
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2;
        const uint8_t *entry = bank + BankHeaderSize + mid * EntrySize;
        const unsigned found = read_be16(entry);
        if (code == found) return entry[2] && entry[3] ? entry[2] : -1;
        if (code < found) hi = mid;
        else lo = mid + 1;
    }
    return -1;
}

OrreXdFontBankResult orre_xd_font_bank_from_source(OrreXdFontCell destination,
    const uint16_t *required, size_t required_count, const uint8_t *source, size_t source_size,
    OrreXdFontBank *output) {
    if (!source || source_size < FontHeaderSize + BankHeaderSize ||
        destination.id != read_be16(source)) return ORRE_XD_FONT_BANK_INVALID;
    const uint32_t next = orre_read_be32(source + 4);
    if (next) {
        if (next < FontHeaderSize + BankHeaderSize || next > source_size)
            return ORRE_XD_FONT_BANK_INVALID;
        source_size = next;
    }
    const uint8_t *bank = source + FontHeaderSize;
    const size_t bank_size = source_size - FontHeaderSize;
    const size_t count = read_be16(bank);
    const size_t data_offset = orre_read_be32(bank + 4);
    if (!count || data_offset < BankHeaderSize + count * EntrySize || data_offset > bank_size)
        return ORRE_XD_FONT_BANK_INVALID;

    OrreXdFontGlyph *glyphs = malloc(count * sizeof *glyphs);
    if (!glyphs) return ORRE_XD_FONT_BANK_NO_MEMORY;
    OrreXdFontBankResult result = ORRE_XD_FONT_BANK_INVALID;
    size_t glyph_count = 0;
    uint16_t previous = 0;
    for (size_t i = 0; i < count; ++i) {
        const uint8_t *entry = bank + BankHeaderSize + i * EntrySize;
        const uint16_t code = read_be16(entry);
        const uint32_t packed = orre_read_be32(entry + 4);
        const size_t bitmap_offset = packed & 0xffffff;
        const size_t length = ((entry[2] + 1u) / 2u) * entry[3];
        if ((i && code <= previous) || bitmap_offset > bank_size - data_offset ||
            length > bank_size - data_offset - bitmap_offset) goto done;
        previous = code;
        if (!length || !drawable_code(code)) continue;
        const int y = (int)(packed >> 24);
        glyphs[glyph_count++] = (OrreXdFontGlyph){code, entry[2], entry[3],
            (int8_t)(y >= 128 ? y - 256 : y), bank + data_offset + bitmap_offset, length};
    }
    result = orre_xd_font_bank_build(destination, required, required_count, glyphs, glyph_count, output);
done:
    free(glyphs);
    return result;
}

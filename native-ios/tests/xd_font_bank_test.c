#include "xd_font_bank.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const OrreXdFontCell cell = {1, 18, 22};
static const unsigned char latin[] = {0x10, 0x20, 0x30, 0x40};
static const unsigned char kana[] = {0x12, 0x30, 0x45, 0x60, 0x78, 0x90};
static const unsigned char kanji[] = {0xd0};
static const OrreXdFontGlyph glyphs[] = {
    {0x0041, 3, 2, 2, latin, sizeof(latin)},
    {0x3042, 3, 3, -4, kana, sizeof(kana)},
    {0x4e00, 1, 1, -128, kanji, sizeof(kanji)},
};
static const uint16_t required[] = {0x4e00, 0x0041, 0x3042};
static const unsigned char expected[] = {
    0x00, 0x01, 18, 22, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x03, 0x00, 0x00, 0x00, 0x00, 0x00, 0x28,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x41, 3, 2, 0x02, 0x00, 0x00, 0x00,
    0x30, 0x42, 3, 3, 0xfc, 0x00, 0x00, 0x04,
    0x4e, 0x00, 1, 1, 0x80, 0x00, 0x00, 0x0c,
    0x10, 0x20, 0x30, 0x40, 0x12, 0x30, 0x45, 0x60,
    0x78, 0x90, 0x00, 0x00, 0xd0, 0x00, 0x00, 0x00,
};

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "XD font bank failed at line %d: %s\n", __LINE__, #test); return 1; } } while (0)

int main(void) {
    OrreXdFontBank bank = {0};
    CHECK(orre_xd_font_bank_build(cell, required, 3, glyphs, 3, &bank) == ORRE_XD_FONT_BANK_OK);
    CHECK(bank.size == sizeof(expected) && memcmp(bank.bytes, expected, bank.size) == 0);
    CHECK(orre_xd_font_bank_advance(&bank, 0x20) == 9 && orre_xd_font_bank_advance(&bank, 0x3000) == 18);
    CHECK(orre_xd_font_bank_advance(&bank, 0x3042) == 3 && orre_xd_font_bank_advance(&bank, 0x4e00) == 1);
    CHECK(orre_xd_font_bank_advance(&bank, 0x3044) == -1);
    unsigned char *const first = bank.bytes;
    CHECK(orre_xd_font_bank_build(cell, required, 3, glyphs, 3, &bank) == ORRE_XD_FONT_BANK_INVALID);
    CHECK(bank.bytes == first && bank.size == sizeof(expected));
    free(bank.bytes);
    bank = (OrreXdFontBank){0};

    const uint16_t one[] = {0x3042};
    CHECK(orre_xd_font_bank_from_source(cell, one, 1, expected, sizeof expected, &bank) ==
          ORRE_XD_FONT_BANK_OK);
    CHECK(bank.bytes[28] == 0xfc && memcmp(bank.bytes + 32, kana, sizeof kana) == 0);
    free(bank.bytes);
    bank = (OrreXdFontBank){0};
    CHECK(orre_xd_font_bank_from_source(cell, one, 1, expected, 56, &bank) ==
          ORRE_XD_FONT_BANK_INVALID);
    uint8_t chained[sizeof expected];
    memcpy(chained, expected, sizeof chained);
    chained[7] = 56;
    CHECK(orre_xd_font_bank_from_source(cell, one, 1, chained, sizeof chained, &bank) ==
          ORRE_XD_FONT_BANK_INVALID);
    CHECK(orre_xd_font_bank_from_source((OrreXdFontCell){0, 18, 22}, one, 1,
          expected, sizeof expected, &bank) == ORRE_XD_FONT_BANK_INVALID);
    CHECK(orre_xd_font_bank_build(cell, one, 1, glyphs, 3, &bank) == ORRE_XD_FONT_BANK_OK);
    CHECK(bank.size == 64 && bank.bytes[15] == 24 && bank.bytes[28] == 0xfc);
    CHECK(memcmp(bank.bytes + 32, kana, sizeof(kana)) == 0);
    for (size_t i = 32 + sizeof(kana); i < bank.size; ++i) CHECK(bank.bytes[i] == 0);
    free(bank.bytes);
    bank = (OrreXdFontBank){0};

    const uint16_t missing[] = {0x0041, 0x0042};
    CHECK(orre_xd_font_bank_build(cell, missing, 2, glyphs, 3, &bank) == ORRE_XD_FONT_BANK_MISSING);
    CHECK(orre_xd_font_bank_build(cell, one, 1, NULL, 0, &bank) == ORRE_XD_FONT_BANK_MISSING);
    const uint16_t repeated[] = {0x3042, 0x3042};
    CHECK(orre_xd_font_bank_build(cell, repeated, 2, glyphs, 3, &bank) == ORRE_XD_FONT_BANK_DUPLICATE);
    const uint16_t control[] = {0xffff};
    CHECK(orre_xd_font_bank_build(cell, control, 1, glyphs, 3, &bank) == ORRE_XD_FONT_BANK_INVALID);
    const uint16_t surrogate[] = {0xd800};
    CHECK(orre_xd_font_bank_build(cell, surrogate, 1, glyphs, 3, &bank) == ORRE_XD_FONT_BANK_INVALID);
    CHECK(orre_xd_font_bank_build((OrreXdFontCell){0xffff, 18, 22}, one, 1, glyphs, 3, &bank) == ORRE_XD_FONT_BANK_INVALID);
    CHECK(orre_xd_font_bank_build((OrreXdFontCell){1, 0, 22}, one, 1, glyphs, 3, &bank) == ORRE_XD_FONT_BANK_INVALID);
    CHECK(orre_xd_font_bank_build(cell, one, 0, glyphs, 3, &bank) == ORRE_XD_FONT_BANK_INVALID);
    CHECK(orre_xd_font_bank_build(cell, one, SIZE_MAX, glyphs, 3, &bank) == ORRE_XD_FONT_BANK_LIMIT);
    CHECK(orre_xd_font_bank_build(cell, one, 1, glyphs, SIZE_MAX, &bank) == ORRE_XD_FONT_BANK_LIMIT);

    OrreXdFontGlyph rejected[] = {glyphs[0], glyphs[1]};
    rejected[1].bitmap_size = sizeof(kana) - 1;
    CHECK(orre_xd_font_bank_build(cell, one, 1, rejected, 2, &bank) == ORRE_XD_FONT_BANK_INVALID);
    rejected[1].bitmap_size = sizeof(kana) + 1;
    CHECK(orre_xd_font_bank_build(cell, one, 1, rejected, 2, &bank) == ORRE_XD_FONT_BANK_INVALID);
    rejected[1] = glyphs[1];
    rejected[1].bitmap = NULL;
    CHECK(orre_xd_font_bank_build(cell, one, 1, rejected, 2, &bank) == ORRE_XD_FONT_BANK_INVALID);
    rejected[1] = glyphs[0];
    CHECK(orre_xd_font_bank_build(cell, one, 1, rejected, 2, &bank) == ORRE_XD_FONT_BANK_DUPLICATE);
    rejected[0] = glyphs[1];
    CHECK(orre_xd_font_bank_build(cell, one, 1, rejected, 2, &bank) == ORRE_XD_FONT_BANK_INVALID);
    CHECK(!bank.bytes && !bank.size);
    puts("PASS: XD font bank BE layout, padding, metrics, coverage and rejected inputs");
    return 0;
}

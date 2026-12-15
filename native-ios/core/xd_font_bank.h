#ifndef ORRE_XD_FONT_BANK_H
#define ORRE_XD_FONT_BANK_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint16_t id;
    uint8_t width, height;
} OrreXdFontCell;

typedef struct {
    uint16_t codepoint;
    uint8_t width, height;
    int8_t y_offset;
    const unsigned char *bitmap;
    size_t bitmap_size;
} OrreXdFontGlyph;

typedef struct {
    unsigned char *bytes;
    size_t size;
} OrreXdFontBank;

typedef enum {
    ORRE_XD_FONT_BANK_OK,
    ORRE_XD_FONT_BANK_INVALID,
    ORRE_XD_FONT_BANK_DUPLICATE,
    ORRE_XD_FONT_BANK_MISSING,
    ORRE_XD_FONT_BANK_LIMIT,
    ORRE_XD_FONT_BANK_NO_MEMORY
} OrreXdFontBankResult;

/* 対象フォント1個を生成する。glyphsは出所と寸法を照合済みの字形をコード順に並べる。
 * requiredは順不同。重複、欠字、不完全なビットマップを拒否する。
 * outputはゼロ初期化して渡す。失敗時は変更せず、成功時のbytesは呼出元がfreeする。 */
OrreXdFontBankResult orre_xd_font_bank_build(OrreXdFontCell cell, const uint16_t *required,
    size_t required_count, const OrreXdFontGlyph *glyphs, size_t glyph_count, OrreXdFontBank *output);

/* Decode one supplied GC font block and generate the requested target bank.
 * source_size includes the source block header and is bounded by the caller. */
OrreXdFontBankResult orre_xd_font_bank_from_source(OrreXdFontCell destination,
    const uint16_t *required, size_t required_count, const uint8_t *source, size_t source_size,
    OrreXdFontBank *output);

/* Advance of a literal in an already validated official font bank, or -1 if absent. */
int orre_xd_font_bank_advance(const OrreXdFontBank *bank, unsigned code);
#endif

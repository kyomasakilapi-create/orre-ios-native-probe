#include "xd_japanese.h"
#include "xd_message_source.h"
#include <string.h>

typedef struct {
    unsigned code;
    uint8_t operands[4];
    size_t size;
} Token;

static int next_token(const uint8_t **data, size_t *remaining, Token *token) {
    if (*remaining < 2) return 0;
    token->code = (unsigned)(*data)[0] << 8 | (*data)[1];
    token->size = 2;
    if (token->code == 0xffff) {
        if (*remaining < 3) return 0;
        token->code = 0x10000 | (*data)[2];
        int operands = orre_xd_message_control_payload((*data)[2]);
        if (operands < 0 || (size_t)operands > *remaining - 3) return 0;
        token->size = 3 + (size_t)operands;
        memcpy(token->operands, *data + 3, (size_t)operands);
    }
    *data += token->size;
    *remaining -= token->size;
    return 1;
}

size_t orre_xd_japanese_payload_size(const uint8_t *data, size_t size) {
    const uint8_t *start = data;
    Token token;
    while (next_token(&data, &size, &token)) {
        if (!token.code) return (size_t)(data - start) - 2;
    }
    return 0;
}

typedef struct {
    const uint8_t *text;
    size_t remaining;
    unsigned font, line, widest;
} Measure;

static int line_break(unsigned code) {
    return code == 0x10000 || code == 0x10002 || code == 0x10003 || code == 0x1006d || code == 0x1006e;
}

static OrreXdJapaneseResult segment(Measure *m, Token *control, unsigned *advance, OrreXdGlyphWidth width,
                                     int translated) {
    *advance = 0;
    while (next_token(&m->text, &m->remaining, control)) {
        unsigned code = control->code;
        if (!code) return ORRE_XD_JP_OK;
        if (line_break(code)) {
            if (m->line > m->widest) m->widest = m->line;
            m->line = 0;
            continue;
        }
        if (code > 0xffff) {
            // Ruby, movement and variable arguments remain in the original interpreter.
            // Their own widths can only be bounded when the surrounding text matches the original envelope.
            if (code == 0x10007 && control->operands[0] <= 1) m->font = control->operands[0];
            else if (code == 0x10007) return ORRE_XD_JP_CONTROL;
            return ORRE_XD_JP_OK;
        }
        int measured = width(m->font, code);
        if (measured < 0) return translated ? ORRE_XD_JP_GLYPH : ORRE_XD_JP_ORIGINAL_GLYPH;
        unsigned pixels = (unsigned)measured;
        // A Japanese opening quote can add an indent in the native renderer.
        if (translated && code == 0x300c) pixels += 32;
        if (pixels > 1024 || m->line > 32768 || *advance > 32768) return ORRE_XD_JP_WIDTH;
        m->line += pixels;
        *advance += pixels;
    }
    return ORRE_XD_JP_FORMAT;
}

OrreXdJapaneseResult orre_xd_japanese_measure(const uint8_t *original, size_t original_size,
    const uint8_t *translation, size_t translation_size, unsigned font, OrreXdGlyphWidth width,
    OrreXdJapaneseWidths *widths) {
    if (widths) *widths = (OrreXdJapaneseWidths){0};
    Measure a = {original, original_size, font, 0, 0}, b = {translation, translation_size, font, 0, 0};
    unsigned prefix_a = 0, prefix_b = 0;
    int constrained = 0;
    unsigned constrained_over = 0;
    for (;;) {
        Token original_control = {0}, new_control = {0};
        unsigned x, y;
        OrreXdJapaneseResult result = segment(&a, &original_control, &x, width, 0);
        if (result) return result;
        result = segment(&b, &new_control, &y, width, 1);
        if (result) return result;
        if (original_control.code != new_control.code || original_control.size != new_control.size ||
            (original_control.size > 3 &&
             memcmp(original_control.operands, new_control.operands, original_control.size - 3)))
            return ORRE_XD_JP_CONTROL;
        prefix_a += x;
        prefix_b += y;
        if (y > x && y - x > constrained_over) constrained_over = y - x;
        if (prefix_b > prefix_a && prefix_b - prefix_a > constrained_over) constrained_over = prefix_b - prefix_a;
        if (b.line > a.line && b.line - a.line > constrained_over) constrained_over = b.line - a.line;
        if (!new_control.code) break;
        // Colour and font selection do not insert text or move the cursor.
        if (new_control.code != 0x10007 && new_control.code != 0x10008 && new_control.code != 0x10009)
            constrained = 1;
    }
    if (a.line > a.widest) a.widest = a.line;
    if (b.line > b.widest) b.widest = b.line;
    const unsigned line_over = b.widest > a.widest ? b.widest - a.widest : 0;
    const unsigned segment_over = constrained ? constrained_over : 0;
    if (widths) *widths = (OrreXdJapaneseWidths){a.widest, b.widest, line_over, segment_over};
    return line_over || segment_over ? ORRE_XD_JP_WIDTH : ORRE_XD_JP_OK;
}

OrreXdJapaneseResult orre_xd_japanese_fit(const uint8_t *original, size_t original_size,
    const uint8_t *translation, size_t translation_size, unsigned font, OrreXdGlyphWidth width) {
    return orre_xd_japanese_measure(original, original_size, translation, translation_size, font, width, NULL);
}

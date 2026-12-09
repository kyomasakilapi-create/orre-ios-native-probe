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
    token->code = (unsigned)(*data)[0] | (unsigned)(*data)[1] << 8;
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

size_t orre_xd_japanese_canonical(const uint8_t *data, size_t size, uint8_t *be, size_t capacity) {
    size_t used = 0;
    Token token;
    while (next_token(&data, &size, &token)) {
        if (!token.code) return used;
        if (token.size > capacity - used) return 0;
        if (token.code > 0xffff) {
            be[used] = be[used+1] = 0xff;
            be[used+2] = (uint8_t)token.code;
            memcpy(be + used + 3, token.operands, token.size - 3);
        } else {
            be[used] = (uint8_t)(token.code >> 8);
            be[used+1] = (uint8_t)token.code;
        }
        used += token.size;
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
        if (measured < 0) return translated ? ORRE_XD_JP_GLYPH : ORRE_XD_JP_WIDTH;
        unsigned pixels = (unsigned)measured;
        // A Japanese opening quote can add an indent in the native renderer.
        if (translated && code == 0x300c) pixels += 32;
        if (pixels > 1024 || m->line > 32768 || *advance > 32768) return ORRE_XD_JP_WIDTH;
        m->line += pixels;
        *advance += pixels;
    }
    return ORRE_XD_JP_FORMAT;
}

OrreXdJapaneseResult orre_xd_japanese_fit(const uint8_t *original, size_t original_size,
    const uint8_t *translation, size_t translation_size, unsigned font, OrreXdGlyphWidth width) {
    Measure a = {original, original_size, font, 0, 0}, b = {translation, translation_size, font, 0, 0};
    unsigned prefix_a = 0, prefix_b = 0;
    int constrained = 0, wider_segment = 0;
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
        if (y > x || prefix_b > prefix_a || b.line > a.line) wider_segment = 1;
        if (!new_control.code) break;
        // Colour and font selection do not insert text or move the cursor.
        if (new_control.code != 0x10007 && new_control.code != 0x10008 && new_control.code != 0x10009)
            constrained = 1;
    }
    if (a.line > a.widest) a.widest = a.line;
    if (b.line > b.widest) b.widest = b.line;
    return b.widest > a.widest || (constrained && wider_segment) ? ORRE_XD_JP_WIDTH : ORRE_XD_JP_OK;
}

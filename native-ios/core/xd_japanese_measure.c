#include "xd_japanese.h"
#include "xd_message_source.h"
#include <stdlib.h>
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
    return code == 0x10000 || code == 0x10001 || code == 0x10002 || code == 0x10003 ||
           code == 0x1006d || code == 0x1006e;
}

int orre_xd_japanese_dialogue_samples(const uint8_t *text, size_t bytes, unsigned font,
    OrreXdDialogueAdvance advance, OrreXdDialogueLine line, OrreXdDialoguePage page, void *context, unsigned *flags) {
    if (!text || !advance || !line || !page || !flags || bytes <= 2 || bytes > 65538 ||
        orre_xd_japanese_payload_size(text, bytes) != bytes - 2) return 0;
    unsigned characters = 0, rows = 0;
    int pixels = 0, ruby = 0, quote = 0;
    *flags = 0;
    Token token;
    while (next_token(&text, &bytes, &token)) {
        const unsigned code = token.code;
        if (!code || line_break(code)) {
            if (code) *flags |= ORRE_XD_DIALOGUE_OTHER_CONTROL;
            if (code || characters || rows) {
                line(context, characters, pixels);
                ++rows;
            }
            if (code != 0x10000 && code != 0x10001) {
                if (rows) page(context, rows);
                if (!code) return 1;
                rows = 0;
            }
            characters = 0;
            pixels = quote ? advance(context, font, 0x3000) : 0;
        } else if (code >= 0x10004 && code <= 0x10006) {
            *flags |= ORRE_XD_DIALOGUE_RUBY;
            ruby = code == 0x10005;
        } else if (code > 0xffff) {
            *flags |= ORRE_XD_DIALOGUE_OTHER_CONTROL;
            if (code == 0x10007) font = token.operands[0];
        } else if (!ruby) {
            const int width = advance(context, font, code);
            if (width <= 0 || width > 1024) pixels = -1;
            else if (pixels >= 0) pixels += width;
            if (code == 0x300c) quote = 1;
            else if (code == 0x300d) quote = 0;
            ++characters;
        }
    }
    return 0;
}

static unsigned substitution_cells(unsigned code) {
    if (code >= 0x0d && code <= 0x14) {
        if (code == 0x0d || code == 0x0e) return 32;
        return 11;
    }
    if (code >= 0x15 && code <= 0x27) return code == 0x24 ? 32 : 16;
    if (code >= 0x28 && code <= 0x37) return code == 0x31 || code == 0x37 ? 32 : 16;
    if (code == 0x39) return 16;
    if (code >= 0x41 && code <= 0x51) return 16;
    if (code >= 0x55 && code <= 0x59) return 32;
    if ((code >= 0x5f && code <= 0x69) || code == 0x6b || code == 0x6c) return 16;
    return 0;
}

typedef struct { unsigned plain, estimated, expanded, lines; size_t storage; } TextSize;

static OrreXdJapaneseResult layout_size(const uint8_t *bytes, size_t size, unsigned font, OrreXdGlyphWidth width,
                                        OrreXdBoxDigits digits, int pack, TextSize *result) {
    unsigned line = 0, reserves = 0, digit_width = 0, digit_estimate = 0, rows = 1;
    int quote = 0, ruby = 0;
    *result = (TextSize){.lines = 1};
    Token token;
    while (next_token(&bytes, &size, &token)) {
        const unsigned code = token.code;
        if (!code || line_break(code)) {
            if (line > result->plain) result->plain = line;
            if (line + reserves + digit_estimate > result->estimated)
                result->estimated = line + reserves + digit_estimate;
            if (line + reserves + digit_width > result->expanded)
                result->expanded = line + reserves + digit_width;
            if (rows > result->lines) result->lines = rows;
            if (!code) return ORRE_XD_JP_OK;
            if (code == 0x10000 || code == 0x10001) ++rows;
            else rows = 1;
            // The renderer indents the following line inside a Japanese quotation.
            const int indent = quote ? width(font, 0x3000) : 0;
            if (indent < 0) return ORRE_XD_JP_GLYPH;
            line = (unsigned)indent;
            reserves = digit_width = digit_estimate = 0;
        } else if (code <= 0xffff) {
            int pixels = width(font, code);
            if (pixels <= 0) return ORRE_XD_JP_GLYPH;
            if (pixels > 1024 || (pack && line > 32768)) return ORRE_XD_JP_WIDTH;
            if (pack || ruby != 2) line += (unsigned)pixels;
            if (code == 0x300c && ruby != 2) quote = 1;
            else if (code == 0x300d) quote = 0;
        } else if (!pack && code >= 0x10004 && code <= 0x10006) {
            ruby = code == 0x10006 ? 0 : (int)(code - 0x10003);
        } else if (code == 0x10007) {
            if (pack && token.operands[0] > 1) return ORRE_XD_JP_CONTROL;
            font = token.operands[0];
        } else if (pack && code == 0x10034 && digits.cells && digits.font == font) {
            digit_estimate += substitution_cells(0x34) * (font ? 12 : 16);
            digit_width += digits.pixels;
            result->storage += 2 * digits.cells;
            continue;
        } else if (pack) {
            const unsigned cells = substitution_cells(code & 0xff);
            reserves += cells * (font ? 12 : 16);
            if (cells) {
                result->storage += 2 * cells;
                continue;
            }
        }
        result->storage += token.size;
    }
    return ORRE_XD_JP_FORMAT;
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
        if (measured <= 0) return translated ? ORRE_XD_JP_GLYPH : ORRE_XD_JP_ORIGINAL_GLYPH;
        unsigned pixels = (unsigned)measured;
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
    if (widths) *widths = (OrreXdJapaneseWidths){.original = a.widest, .translated = b.widest,
        .line_over = line_over, .control_over = segment_over};
    return line_over || segment_over ? ORRE_XD_JP_WIDTH : ORRE_XD_JP_OK;
}

OrreXdJapaneseResult orre_xd_japanese_layout_box_digits(const uint8_t *original, size_t original_size,
    const uint8_t *translation, size_t translation_size, unsigned font, OrreXdGlyphWidth width,
    OrreXdTextBox box, OrreXdTextBox *observed, OrreXdJapaneseWidths *widths, OrreXdBoxDigits digits) {
    OrreXdJapaneseResult legacy = orre_xd_japanese_measure(original, original_size, translation, translation_size,
                                                         font, width, widths);
    if (legacy != ORRE_XD_JP_OK && legacy != ORRE_XD_JP_WIDTH) return legacy;
    TextSize a, b;
    OrreXdJapaneseResult result = layout_size(original, original_size, font, width, digits, 1, &a);
    if (result != ORRE_XD_JP_OK) return result == ORRE_XD_JP_GLYPH ? ORRE_XD_JP_ORIGINAL_GLYPH : result;
    result = layout_size(translation, translation_size, font, width, digits, 1, &b);
    if (result != ORRE_XD_JP_OK) return result;
    if (a.expanded > observed->width) observed->width = a.expanded;
    if (a.lines > observed->lines) observed->lines = a.lines;
    const unsigned limit = box.width ? box.width : observed->width;
    const unsigned line_limit = box.lines ? box.lines : observed->lines;
    const unsigned line_over = b.plain > limit ? b.plain - limit : 0;
    const unsigned expanded_over = b.expanded > limit ? b.expanded - limit : 0;
    const unsigned estimate_over = b.estimated > limit ? b.estimated - limit : 0;
    const unsigned count_over = b.lines > line_limit ? b.lines - line_limit : 0;
    const unsigned storage_over = digits.capacity && b.storage > digits.capacity ?
        (unsigned)(b.storage - digits.capacity) : 0;
    // A measured frame is a hard limit. Allow conventional rounding/padding only for the observed fallback.
    const unsigned margin = !box.width && limit && !count_over && !storage_over && expanded_over <= 8 ? expanded_over : 0;
    *widths = (OrreXdJapaneseWidths){a.plain, b.plain, line_over, estimate_over > line_over ? estimate_over - line_over : 0,
        limit, b.lines, line_limit, count_over, legacy == ORRE_XD_JP_WIDTH, box.width != 0, margin,
        b.expanded, b.estimated, storage_over};
    return expanded_over > margin || count_over || storage_over ? ORRE_XD_JP_WIDTH : ORRE_XD_JP_OK;
}

OrreXdJapaneseResult orre_xd_japanese_layout(const uint8_t *original, size_t original_size,
    const uint8_t *translation, size_t translation_size, unsigned font, OrreXdGlyphWidth width,
    OrreXdTextBox box, OrreXdTextBox *observed, OrreXdJapaneseWidths *widths) {
    return orre_xd_japanese_layout_box_digits(original, original_size, translation, translation_size,
                                             font, width, box, observed, widths, (OrreXdBoxDigits){0});
}

OrreXdJapaneseResult orre_xd_official_layout(const uint8_t *text, size_t size, unsigned font,
    OrreXdGlyphWidth width, OrreXdTextBox box, OrreXdJapaneseWidths *widths) {
    TextSize line;
    const OrreXdJapaneseResult result = layout_size(text, size, font, width, (OrreXdBoxDigits){0}, 0, &line);
    if (result != ORRE_XD_JP_OK) return result;
    *widths = (OrreXdJapaneseWidths){.translated = line.plain,
        .lines = line.lines, .limit = box.width, .line_limit = box.lines, .box_limit = box.width != 0};
    if (box.width && line.plain > box.width) widths->line_over = line.plain - box.width;
    if (box.lines && line.lines > box.lines) widths->line_count_over = line.lines - box.lines;
    return ORRE_XD_JP_OK;
}

static int dialogue_break_allowed(unsigned before, unsigned after) {
    if (!before || after == 0x20 || after == 0x3000) return 0;
    switch (before) {
        case '(': case '[': case 0x3008: case 0x300a: case 0x300c: case 0x300e:
        case 0x3010: case 0x3014: case 0xff08: case 0xff3b: return 0;
    }
    switch (after) {
        case ',': case '.': case '!': case '?': case ')': case ']': case ':': case ';':
        case 0x3001: case 0x3002: case 0x3005: case 0x3009: case 0x300b: case 0x300d:
        case 0x300f: case 0x3011: case 0x3015: case 0x30fb: case 0x30fc:
        case 0x3041: case 0x3043: case 0x3045: case 0x3047: case 0x3049: case 0x3063:
        case 0x3083: case 0x3085: case 0x3087: case 0x308e:
        case 0x30a1: case 0x30a3: case 0x30a5: case 0x30a7: case 0x30a9: case 0x30c3:
        case 0x30e3: case 0x30e5: case 0x30e7: case 0x30ee: case 0xff01: case 0xff09:
        case 0xff0c: case 0xff0e: case 0xff1a: case 0xff1b: case 0xff1f: case 0xff3d: return 0;
    }
    return before == 0x20 || (before >= 0x3000 && before <= 0x9fff) ||
           (after >= 0x3000 && after <= 0x9fff);
}

uint64_t orre_xd_official_label_rows(const uint8_t *text, size_t size, unsigned font, OrreXdGlyphWidth width) {
    uint64_t result = 0;
    unsigned line = 0, row = 0;
    Token token;
    while (next_token(&text, &size, &token)) {
        const unsigned code = token.code;
        if (!code || code == 0x10000 || code == 0x10001) {
            if (!line || line > 1024 || row >= 4) return 0;
            result |= (uint64_t)line << (16 * row++);
            if (!code) return result;
            line = 0;
        } else if (code <= 0xffff) {
            const int pixels = width(font, code);
            if (pixels <= 0 || pixels > 1024 || line > 1024) return 0;
            line += (unsigned)pixels;
        } else if (code == 0x10007) {
            // Mixed metrics use the original text placement.
            if (token.operands[0] != font) return 0;
        } else if (code != 0x10008 && code != 0x10052 && code != 0x10053 && code != 0x1005b && code != 0x1005c) {
            return 0;
        }
    }
    return 0;
}

typedef struct {
    const uint8_t *cursor;
    unsigned font;
    unsigned line, cells, previous;
    int quote, ruby;
} ReflowLine;

static unsigned line_spacing(unsigned line, unsigned cells, unsigned limit) {
    if (line <= limit) return 0;
    if (cells < 2) return 5;
    return (line - limit + cells - 2) / (cells - 1);
}

static size_t reflow(const uint8_t *text, size_t size, unsigned font, OrreXdGlyphWidth width,
    OrreXdTextBox box, uint8_t *output, size_t capacity, unsigned *spacing, int *row_limit) {
    *spacing = 0;
    *row_limit = 0;
    if (!text || !output || !box.width || !box.lines || box.kind == ORRE_TEXT_BUTTON || size > capacity) return 0;
    const uint8_t *end = text + size;
    const uint8_t *breaks[32];
    unsigned count = 0, page_rows = 1, compressed = 0;
    int no_extra_rows = 0;
    ReflowLine line = {.cursor = text, .font = font}, candidate = {0}, ruby_start = {0};
    Token token;
    while (line.cursor < end) {
        const ReflowLine before = line;
        size_t remaining = (size_t)(end - line.cursor);
        if (!next_token(&line.cursor, &remaining, &token)) return 0;
        const unsigned code = token.code;
        if (!code || line_break(code)) {
            if (line.ruby) return 0;
            if (line.line > box.width) {
                if (!no_extra_rows && candidate.cursor && count < sizeof breaks / sizeof *breaks &&
                    page_rows < box.lines) {
                    breaks[count++] = candidate.cursor;
                    ++page_rows;
                    line = candidate;
                    line.cells = line.previous = 0;
                    const int indent = line.quote ? width(line.font, 0x3000) : 0;
                    if (indent < 0) return 0;
                    line.line = (unsigned)indent;
                    candidate.cursor = NULL;
                    continue;
                }
                if (!no_extra_rows) {
                    // Another line would exceed the box. Re-evaluate the original lines for tracking.
                    if (page_rows < box.lines) return 0;
                    no_extra_rows = *row_limit = 1;
                    line = (ReflowLine){.cursor = text, .font = font};
                    candidate.cursor = NULL;
                    count = compressed = 0;
                    page_rows = 1;
                    continue;
                }
                const unsigned needed = line_spacing(line.line, line.cells, box.width);
                if (needed > compressed) compressed = needed;
            }
            if (!code) {
                if (no_extra_rows) {
                    if (compressed <= 4) *spacing = compressed;
                    return 0;
                }
                if (!count || count > (capacity - size) / 3) return 0;
                uint8_t *target = output;
                const uint8_t *start = text;
                for (unsigned i = 0; i < count; ++i) {
                    const size_t span = (size_t)(breaks[i] - start);
                    memcpy(target, start, span);
                    target += span;
                    *target++ = 0xff;
                    *target++ = 0xff;
                    *target++ = 0;
                    start = breaks[i];
                }
                memcpy(target, start, (size_t)(end - start));
                return size + 3 * count;
            }
            page_rows = (code == 0x10000 || code == 0x10001) ? page_rows + 1 : 1;
            if (page_rows > box.lines && !no_extra_rows && count) {
                no_extra_rows = *row_limit = 1;
                line = (ReflowLine){.cursor = text, .font = font};
                candidate.cursor = NULL;
                count = compressed = 0;
                page_rows = 1;
                continue;
            }
            const int indent = line.quote ? width(line.font, 0x3000) : 0;
            if (indent < 0) return 0;
            line.line = (unsigned)indent;
            line.cells = line.previous = 0;
            candidate.cursor = NULL;
        } else if (code <= 0xffff) {
            const int pixels = width(line.font, code);
            if (pixels <= 0 || pixels > 1024) return 0;
            if (line.ruby == 2) continue;
            if (line.line <= box.width && dialogue_break_allowed(line.previous, code)) {
                if (!line.ruby) candidate = before;
                if (line.ruby == 1 && ruby_start.cursor) candidate = ruby_start;
            }
            ruby_start.cursor = NULL;
            line.line += (unsigned)pixels;
            ++line.cells;
            line.previous = code;
            if (code == 0x300c) line.quote = 1;
            else if (code == 0x300d) line.quote = 0;
        } else if (code >= 0x10004 && code <= 0x10006) {
            if (code == 0x10004) ruby_start = before;
            line.ruby = code == 0x10006 ? 0 : (int)(code - 0x10003);
        } else if (code == 0x10007) {
            line.font = token.operands[0];
        }
    }
    return 0;
}

static size_t join_lines(const uint8_t *text, size_t size, uint8_t *joined) {
    uint8_t *target = joined;
    unsigned previous = 0;
    Token token;
    while (size) {
        const uint8_t *start = text;
        if (!next_token(&text, &size, &token)) return 0;
        if (token.code == 0x10000 || token.code == 0x10001) {
            if (previous > 0x20 && previous < 0x80 && size >= 2 && text[0] == 0 &&
                text[1] > 0x20 && text[1] < 0x80) {
                *target++ = 0;
                *target++ = 0x20;
            }
        } else {
            memmove(target, start, token.size);
            target += token.size;
        }
        if (!token.code) return (size_t)(target - joined);
        previous = token.code;
    }
    return 0;
}

size_t orre_xd_official_reflow(const uint8_t *text, size_t size, unsigned font, OrreXdGlyphWidth width,
    OrreXdTextBox box, uint8_t *output, size_t capacity, unsigned *spacing) {
    int row_limit;
    const size_t first = reflow(text, size, font, width, box, output, capacity, spacing, &row_limit);
    if (first || !row_limit || box.lines < 2 || size > 65536) return first;

    // Repack the overflowing page before reducing the distance between glyphs.
    uint8_t *joined = malloc(size);
    if (!joined) return 0;
    uint8_t *target = output;
    size_t result = 0;
    const uint8_t *page = text;
    unsigned page_font = font, next_font = font;
    size_t remaining = size;
    Token token;
    while (next_token(&text, &remaining, &token)) {
        const unsigned code = token.code;
        if (code == 0x10007) next_font = token.operands[0];
        if (code && (code < 0x10002 || !line_break(code))) continue;
        const size_t page_size = (size_t)(text - page);
        if (page_size > capacity - result) { result = 0; break; }
        OrreXdJapaneseWidths original;
        // A page terminator is kept in its original position relative to the surrounding pages.
        const unsigned terminator = code ? (unsigned)token.size : 0;
        memcpy(joined, page, page_size - terminator);
        if (code) memset(joined + page_size - terminator, 0, 2);
        const size_t length = page_size - terminator + (code ? 2 : 0);
        size_t written = page_size;
        if (orre_xd_official_layout(joined, length, page_font, width, box, &original) != ORRE_XD_JP_OK) {
            result = 0;
            break;
        }
        if (original.line_over) {
            const size_t simple = join_lines(joined, length, joined);
            if (!simple) { result = 0; break; }
            unsigned tracking;
            int still_full;
            size_t fitted = reflow(joined, simple, page_font, width, box, target, capacity - result, &tracking, &still_full);
            if (!fitted) {
                OrreXdJapaneseWidths measured;
                if (orre_xd_official_layout(joined, simple, page_font, width, box, &measured) != ORRE_XD_JP_OK ||
                    measured.line_over || measured.line_count_over) { result = 0; break; }
                memcpy(target, joined, simple);
                fitted = simple;
            }
            written = fitted;
            if (code) {
                if (written - 2 + token.size > capacity - result) { result = 0; break; }
                written -= 2;
                memcpy(target + written, text - token.size, token.size);
                written += token.size;
            }
        } else {
            memcpy(target, page, page_size);
        }
        result += written;
        if (!code) { *spacing = 0; break; }
        // Formatting and font state crossing a page stay with the original renderer.
        if (code == 0x10002 || code == 0x1006d) { result = 0; break; }
        target += written;
        page = text;
        page_font = next_font;
    }
    free(joined);
    return result;
}

size_t orre_xd_japanese_wrap_dialogue(const uint8_t *text, size_t size, unsigned font, OrreXdGlyphWidth width,
    OrreXdTextBox box, uint8_t *output, size_t capacity) {
    if (box.kind != ORRE_TEXT_DIALOGUE || !box.width || box.lines < 2 || size > capacity || capacity - size < 3)
        return 0;
    const uint8_t *cursor = text;
    size_t remaining = size, candidate = 0;
    const unsigned initial_font = font;
    unsigned line = 0, previous = 0;
    int quote = 0, has_substitution = 0;
    Token token;
    while (next_token(&cursor, &remaining, &token)) {
        const unsigned code = token.code;
        if (!code || line_break(code)) {
            if (line > box.width) {
                if (!candidate || has_substitution) return 0;
                static const uint8_t newline[] = {0xff, 0xff, 0x00};
                memcpy(output, text, candidate);
                memcpy(output + candidate, newline, sizeof newline);
                memcpy(output + candidate + sizeof newline, text + candidate, size - candidate);
                TextSize measured;
                const size_t total = size + sizeof newline;
                return layout_size(output, total, initial_font, width, (OrreXdBoxDigits){0}, 1, &measured) == ORRE_XD_JP_OK &&
                       measured.expanded <= box.width && measured.lines <= box.lines ? total : 0;
            }
            if (!code) return 0;
            const int indent = quote ? width(font, 0x3000) : 0;
            if (indent < 0) return 0;
            line = (unsigned)indent;
            previous = has_substitution = 0;
            candidate = 0;
        } else if (code <= 0xffff) {
            if (line <= box.width && dialogue_break_allowed(previous, code))
                candidate = (size_t)(cursor - text) - token.size;
            const int pixels = width(font, code);
            if (pixels <= 0 || pixels > 1024 || line > 32768) return 0;
            line += (unsigned)pixels;
            previous = code;
            if (code == 0x300c) quote = 1;
            else if (code == 0x300d) quote = 0;
        } else if (code == 0x10007 && token.operands[0] <= 1) {
            font = token.operands[0];
        } else if (code != 0x10008 && code != 0x10009) {
            // Moving a line containing a cursor or variable control needs an interpreter measurement.
            has_substitution = 1;
        }
    }
    return 0;
}

OrreXdJapaneseResult orre_xd_japanese_fit(const uint8_t *original, size_t original_size,
    const uint8_t *translation, size_t translation_size, unsigned font, OrreXdGlyphWidth width) {
    return orre_xd_japanese_measure(original, original_size, translation, translation_size, font, width, NULL);
}

void orre_xd_japanese_glyphs(const uint8_t *text, size_t size, unsigned font,
    void (*visit)(void *context, unsigned font, unsigned code), void *context) {
    Token token;
    while (next_token(&text, &size, &token) && token.code) {
        if (token.code <= 0xffff) visit(context, font, token.code);
        else if (token.code == 0x10007) font = token.operands[0];
    }
}

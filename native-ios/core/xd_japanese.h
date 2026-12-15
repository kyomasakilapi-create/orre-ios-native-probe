#ifndef ORRE_XD_JAPANESE_H
#define ORRE_XD_JAPANESE_H
#include <stddef.h>
#include <stdint.h>
#include "xd_official_text.h"
#ifdef __cplusplus
extern "C" {
#endif

enum { ORRE_TEXT_UNKNOWN, ORRE_TEXT_DIALOGUE, ORRE_TEXT_MENU, ORRE_TEXT_BUTTON, ORRE_TEXT_KIND_COUNT };
typedef struct { unsigned kind, width, lines; } OrreXdTextBox;
typedef struct {
    void *context;
    const void *banks[2];  /* BE FontBlock, retained by the boot host */
    size_t sizes[2];
    void *guest_banks[2];
    const void *official_banks[2];
    size_t official_sizes[2];
    void *guest_official_banks[2];
    void *official_text_pool;
    size_t official_text_bytes;
    void *text_pool;
    size_t text_bytes;
    void *(*translate)(void *context, uint32_t key, unsigned font, const uint8_t *source, size_t extent,
                       OrreXdTextBox box, const void *bank);
    void (*origin)(void *context, const void *bank, const OrreXdTextOrigin *origin);
    void (*drawn)(void *context, const void *cursor);
    uint64_t (*label)(void *context, const void *base, unsigned font);
    unsigned (*spacing)(void *context, const void *base);
    void *(*trainer_name)(void *context, const void *table, unsigned row, unsigned original_key, const void *bank, const void *original);
    void (*title_images)(void *context, const OrreXdTextOrigin *origin, void *image, size_t extent);
    struct { uint32_t key; OrreXdTextBox box; } boxes[128];
} OrreXdJapanese;
typedef int (*OrreXdGlyphWidth)(unsigned font, unsigned code);

typedef enum {
    ORRE_XD_JP_OK, ORRE_XD_JP_FORMAT, ORRE_XD_JP_CONTROL, ORRE_XD_JP_GLYPH, ORRE_XD_JP_WIDTH, ORRE_XD_JP_ORIGINAL_GLYPH
} OrreXdJapaneseResult;

/* Guest message bytes are big-endian. The SHA-256 payload excludes the terminator. */
enum { ORRE_XD_DIALOGUE_RUBY = 1, ORRE_XD_DIALOGUE_OTHER_CONTROL = 2 };
typedef int (*OrreXdDialogueAdvance)(void *context, unsigned font, unsigned code);
typedef void (*OrreXdDialogueLine)(void *context, unsigned characters, int pixels);
typedef void (*OrreXdDialoguePage)(void *context, unsigned lines);
/* Literal text and ruby bases only. Substitutions are evaluated by the game.
 * A negative width means the official font could not measure that line. */
int orre_xd_japanese_dialogue_samples(const uint8_t *text, size_t bytes, unsigned font,
    OrreXdDialogueAdvance advance, OrreXdDialogueLine line, OrreXdDialoguePage page, void *context, unsigned *flags);

size_t orre_xd_japanese_payload_size(const uint8_t *guest, size_t size);
typedef struct {
    unsigned original, translated, line_over, control_over;
    unsigned limit, lines, line_limit, line_count_over, legacy_over, box_limit, margin;
    unsigned expanded, estimate, storage_over;
} OrreXdJapaneseWidths;
typedef struct { unsigned font, pixels, cells, capacity; } OrreXdBoxDigits;
OrreXdJapaneseResult orre_xd_japanese_layout(const uint8_t *original, size_t original_size,
    const uint8_t *translation, size_t translation_size, unsigned font, OrreXdGlyphWidth width,
    OrreXdTextBox box, OrreXdTextBox *observed, OrreXdJapaneseWidths *widths);
OrreXdJapaneseResult orre_xd_japanese_layout_box_digits(const uint8_t *original, size_t original_size,
    const uint8_t *translation, size_t translation_size, unsigned font, OrreXdGlyphWidth width,
    OrreXdTextBox box, OrreXdTextBox *observed, OrreXdJapaneseWidths *widths, OrreXdBoxDigits digits);
OrreXdJapaneseResult orre_xd_official_layout(const uint8_t *text, size_t size, unsigned font,
    OrreXdGlyphWidth width, OrreXdTextBox box, OrreXdJapaneseWidths *widths);
/* Measures up to four static label lines, packed into 16-bit widths starting from the low bits. */
uint64_t orre_xd_official_label_rows(const uint8_t *text, size_t size, unsigned font, OrreXdGlyphWidth width);
/* Inserts line breaks without changing page/ruby controls. If the page already uses all rows,
 * returns zero bytes and reports the smallest supported letter-spacing reduction. */
size_t orre_xd_official_reflow(const uint8_t *text, size_t size, unsigned font, OrreXdGlyphWidth width,
    OrreXdTextBox box, uint8_t *output, size_t capacity, unsigned *spacing);
/* Inserts one line break in an existing page only if it fits the measured dialogue box. */
size_t orre_xd_japanese_wrap_dialogue(const uint8_t *text, size_t size, unsigned font, OrreXdGlyphWidth width,
    OrreXdTextBox box, uint8_t *output, size_t capacity);
OrreXdJapaneseResult orre_xd_japanese_measure(const uint8_t *original, size_t original_size,
    const uint8_t *translation, size_t translation_size, unsigned font, OrreXdGlyphWidth width,
    OrreXdJapaneseWidths *widths);
OrreXdJapaneseResult orre_xd_japanese_fit(const uint8_t *original, size_t original_size,
    const uint8_t *translation, size_t translation_size, unsigned font, OrreXdGlyphWidth width);
/* Reports one font/code per glyph in reading order, without exposing control arguments. */
void orre_xd_japanese_glyphs(const uint8_t *text, size_t size, unsigned font,
    void (*visit)(void *context, unsigned font, unsigned code), void *context);
void *orre_xd_japanese_text_alloc(const void *bytes, size_t size);
void *orre_xd_official_text_alloc(const void *bytes, size_t size);

#ifdef __cplusplus
}
#endif
#endif

#ifndef ORRE_XD_JAPANESE_H
#define ORRE_XD_JAPANESE_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    void *context;
    const void *banks[2];  /* BE FontBlock, retained by the boot host */
    size_t sizes[2];
    void *guest_banks[2];
    void *text_pool;
    size_t text_bytes;
    void *(*translate)(void *context, uint32_t key, unsigned font, const uint8_t *source, size_t extent);
} OrreXdJapanese;
typedef int (*OrreXdGlyphWidth)(unsigned font, unsigned code);

typedef enum {
    ORRE_XD_JP_OK, ORRE_XD_JP_FORMAT, ORRE_XD_JP_CONTROL, ORRE_XD_JP_GLYPH, ORRE_XD_JP_WIDTH, ORRE_XD_JP_ORIGINAL_GLYPH
} OrreXdJapaneseResult;

/* Guest message bytes are big-endian. The SHA-256 payload excludes the terminator. */
size_t orre_xd_japanese_payload_size(const uint8_t *guest, size_t size);
typedef struct {
    unsigned original, translated, line_over, control_over;
} OrreXdJapaneseWidths;
OrreXdJapaneseResult orre_xd_japanese_measure(const uint8_t *original, size_t original_size,
    const uint8_t *translation, size_t translation_size, unsigned font, OrreXdGlyphWidth width,
    OrreXdJapaneseWidths *widths);
OrreXdJapaneseResult orre_xd_japanese_fit(const uint8_t *original, size_t original_size,
    const uint8_t *translation, size_t translation_size, unsigned font, OrreXdGlyphWidth width);
void *orre_xd_japanese_text_alloc(const void *bytes, size_t size);

#ifdef __cplusplus
}
#endif
#endif

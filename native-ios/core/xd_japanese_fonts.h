#ifndef ORRE_XD_JAPANESE_FONTS_H
#define ORRE_XD_JAPANESE_FONTS_H
#include "disc_reader.h"
#include "xd_font_bank.h"

enum { OrreXdFontSourceCapacity = 96 };
typedef struct {
    char file[96];
    int member, section, bank;
    uint32_t offset, entry;
    size_t used[2];
} OrreXdFontSource;

typedef struct {
    OrreXdFontBank bank[2];
    size_t found[2];
    size_t wanted[2], registered_entries[2];
    int shared_rel_member, shared_rel_named;
    OrreXdFontSource sources[OrreXdFontSourceCapacity];
    size_t source_count;
    uint16_t *missing_codes[2];
    size_t missing_count[2], untracked[2];
} OrreXdJapaneseFonts;

int orre_xd_japanese_fonts_read(OrreDiscReader *reader, const uint16_t *codes[2],
    const size_t counts[2], OrreXdJapaneseFonts *out);
void orre_xd_japanese_fonts_free(OrreXdJapaneseFonts *fonts);
#endif

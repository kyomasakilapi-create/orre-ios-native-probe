#ifndef ORRE_XD_JAPANESE_FONTS_H
#define ORRE_XD_JAPANESE_FONTS_H
#include "disc_reader.h"
#include "xd_font_bank.h"

typedef struct {
    OrreXdFontBank bank[2];
    size_t found[2];
    size_t wanted[2];
} OrreXdJapaneseFonts;

int orre_xd_japanese_fonts_read(OrreDiscReader *reader, const uint16_t *codes[2],
    const size_t counts[2], OrreXdJapaneseFonts *out);
void orre_xd_japanese_fonts_free(OrreXdJapaneseFonts *fonts);
#endif

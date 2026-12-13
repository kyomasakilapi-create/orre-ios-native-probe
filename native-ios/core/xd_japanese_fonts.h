#ifndef ORRE_XD_JAPANESE_FONTS_H
#define ORRE_XD_JAPANESE_FONTS_H
#include "disc_reader.h"
#include "xd_font_bank.h"

enum { OrreXdFontSourceCapacity = 96 };
enum { OrreXdFontBankOK, OrreXdFontBankOrder, OrreXdFontBankDimensions, OrreXdFontBankBounds };
typedef struct {
    char file[96];
    int member, section, bank;
    uint32_t offset, entry;
    size_t used[2];
    uint32_t entries, blank, id;
    uint16_t first_code, format; /* raw tagFONT_INFO +2, reserved in the original renderer */
    uint8_t cell_width, cell_height;
    unsigned rejection;
} OrreXdFontSource;
typedef struct {
    OrreXdFontSource source;
    uint32_t resource, glyphs;
} OrreXdFontLocation;

typedef struct {
    OrreXdFontBank bank[2];
    size_t found[2];
    size_t wanted[2], registered_entries[2];
    int shared_rel_member, shared_rel_named;
    OrreXdFontSource sources[OrreXdFontSourceCapacity];
    size_t source_count, sources_omitted, adopted_sources;
    size_t locations_expected, locations_validated;
    uint16_t *missing_codes[2];
    size_t missing_count[2], untracked[2];
} OrreXdJapaneseFonts;

int orre_xd_fsys_lzss(const uint8_t *input, size_t size, uint8_t *output, size_t output_size);
int orre_xd_japanese_fonts_read(OrreDiscReader *reader, const uint16_t *codes[2],
    const size_t counts[2], OrreXdJapaneseFonts *out);
int orre_xd_japanese_fonts_read_locations(OrreDiscReader *reader, const uint16_t *codes[2],
    const size_t counts[2], const OrreXdFontLocation *locations, size_t count, OrreXdJapaneseFonts *out);
void orre_xd_japanese_fonts_free(OrreXdJapaneseFonts *fonts);
#endif

/* Invented glyphs and control streams. No disc or text pack is needed. */
#include "xd_japanese.h"
#include "xd_label_layout.h"
#include "xd_japanese_fonts.h"
#include "xd_message_source.h"
#include "guest_access.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct OrreDiscReader { uint8_t disk[131072], fsys[512]; int common, official; };

int orre_disc_reader_inspect(OrreDiscReader *r, OrreDiscLayout *layout) {
    *layout = (OrreDiscLayout){.game_id = "GC6J01", .fst_entries = 2};
    if (r->official) memcpy(layout->game_id, "GXXJ01", 7);
    return 1;
}
int orre_disc_reader_read(OrreDiscReader *r, uint64_t offset, void *to, size_t size) {
    if (offset > sizeof r->disk || size > sizeof r->disk - offset) return 0;
    memcpy(to, r->disk + offset, size);
    return 1;
}
int orre_disc_reader_entry(OrreDiscReader *r, uint32_t entry, OrreDiscFile *file) {
    if (entry != 1) return 0;
    *file = (OrreDiscFile){.entry = entry, .size = sizeof r->fsys};
    return 1;
}
const char *orre_disc_reader_entry_name(OrreDiscReader *r, uint32_t entry) {
    return entry == 1 ? (r->common ? "common.fsys" : "fixture_font.fsys") : NULL;
}
int orre_disc_reader_find(OrreDiscReader *r, const char *name, OrreDiscFile *file) {
    return !strcmp(name, orre_disc_reader_entry_name(r, 1)) && orre_disc_reader_entry(r, 1, file);
}
int orre_disc_reader_read_file(OrreDiscReader *r, uint32_t entry, uint64_t off, void *to, size_t size) {
    if (entry != 1 || off > sizeof r->fsys || size > sizeof r->fsys - off) return 0;
    memcpy(to, r->fsys + off, size);
    return 1;
}

static void message_bank(uint8_t *bank, unsigned group, unsigned key, unsigned character) {
    bank[1] = (uint8_t)group;
    bank[3] = 1;
    bank[5] = 1;
    bank[6] = 'J';
    bank[7] = 'P';
    orre_write_be32(bank + 16, key);
    orre_write_be32(bank + 20, 24);
    bank[24] = character >> 8;
    bank[25] = character & 255;
    bank[26] = 0xff;
    bank[27] = 0xff;
    bank[28] = 0x34;
}

static void fsys(OrreDiscReader *disc, uint32_t id, const char *name) {
    memcpy(disc->fsys, "FSYS", 4);
    orre_write_be32(disc->fsys + 0x0c, 1);
    orre_write_be32(disc->fsys + 0x18, 0x40);
    orre_write_be32(disc->fsys + 0x40, 0x48);
    orre_write_be32(disc->fsys + 0x48, 0x50);
    orre_write_be32(disc->fsys + 0x50, id);
    orre_write_be32(disc->fsys + 0x54, 0x100);
    orre_write_be32(disc->fsys + 0x58, 0x100);
    orre_write_be32(disc->fsys + 0x70, 7);
    orre_write_be32(disc->fsys + 0x74, 0x90);
    memcpy(disc->fsys + 0x90, name, strlen(name) + 1);
}

static void official_lookup(void) {
    OrreDiscReader jp = {0}, us = {0};
    const uint32_t key = (4u << 20) | 99, source_id = 0x221;
    fsys(&us, source_id, "fixture_dialogue");
    fsys(&jp, 0x321, "fixture_dialogue");
    message_bank(jp.fsys + 0x100, 4, 99, 0x3044);
    orre_write_be32(jp.disk + 0x420, 0x600);
    orre_write_be32(jp.disk + 0x600 + 10 * 4, 0x100);
    orre_write_be32(jp.disk + 0x600 + 0x90 + 10 * 4, 0x100);
    message_bank(jp.disk + 0x700, 4, 99, 0x3042);
    message_bank(jp.disk + 0x740, 4, 101, 0x3046);
    const OrreXdTextOrigin dol = {.kind = ORRE_XD_ORIGIN_DOL};
    OrreXdTextOrigin archive = {.kind = ORRE_XD_ORIGIN_FSYS, .resource = source_id, .archive = "fixture_font.fsys"};
    size_t size = 0;
    OrreXdMessageSource entry;
    uint8_t *bank = orre_xd_official_banks(&jp, &us, &dol, 4, 1, &size);
    assert(bank && orre_xd_official_message(bank, size, key, &entry) && entry.bytes[1] == 0x42);
    assert(!orre_xd_official_message(bank, size, key + 1, &entry));
    assert(orre_xd_official_message(bank, size, key + 2, &entry) && entry.bytes[1] == 0x46);
    free(bank);
    message_bank(jp.disk + 0x740, 4, 99, 0x3046);
    bank = orre_xd_official_banks(&jp, &us, &dol, 4, 1, &size);
    assert(bank && !orre_xd_official_message(bank, size, key, &entry));
    free(bank);
    bank = orre_xd_official_banks(&jp, &us, &archive, 4, 1, &size);
    assert(bank && orre_xd_official_message(bank, size, key, &entry) && entry.bytes[1] == 0x44);
    const uint8_t english[] = {0, 'A', 0xff, 0xff, 0x34, 0, 0};
    const uint8_t other_control[] = {0, 'B', 0xff, 0xff, 0x35, 0, 0};
    OrreXdControlDifference difference;
    assert(!orre_xd_official_same_controls(other_control, sizeof other_control, entry.bytes, entry.length + 2, &difference));
    assert(difference.original[0x35] == 1 && !difference.candidate[0x35]);
    assert(!difference.original[0x34] && difference.candidate[0x34] == 1);
    assert(orre_xd_official_same_controls(english, sizeof english, entry.bytes, entry.length + 2, &difference));
    assert(!orre_xd_official_same_controls(english, sizeof english, entry.bytes, entry.length + 1, &difference));
    assert(difference.malformed);
    free(bank);
    jp.fsys[0x90] = 'X';
    assert(!orre_xd_official_banks(&jp, &us, &archive, 4, 1, &size));
    jp.fsys[0x90] = 'f';
    archive.resource++;
    assert(!orre_xd_official_banks(&jp, &us, &archive, 4, 1, &size));
    jp.common = 1;
    fsys(&jp, 0x321, "common_rel");
    uint8_t *rel = jp.fsys + 0x100;
    memset(rel, 0, 0x100);
    orre_write_be32(rel, 1);
    orre_write_be32(rel + 0x0c, 1);
    orre_write_be32(rel + 0x10, 0x40);
    orre_write_be32(rel + 0x1c, 3);
    orre_write_be32(rel + 0x40, 0x48);
    orre_write_be32(rel + 0x44, 0x80);
    message_bank(rel + 0x48, 4, 99, 0x304a);
    const OrreXdTextOrigin common = {.kind = ORRE_XD_ORIGIN_REL};
    bank = orre_xd_official_banks(&jp, &us, &common, 4, 1, &size);
    assert(bank && orre_xd_official_message(bank, size, key, &entry) && entry.bytes[1] == 0x4a);
    free(bank);
}

static int width(unsigned font, unsigned code) {
    if (font > 1 || code == 0x3046) return -1;
    if (code == 0x3048) return 0;
    return code < 0x80 ? 6 : 10;
}

static int dialogue_width(unsigned font, unsigned code) {
    return code == 0x3044 ? 5 : width(font, code);
}

typedef struct {
    unsigned characters[4], rows[2], lines, pages;
    int pixels[4];
} DialogueFixture;

static int sample_advance(void *context, unsigned font, unsigned code) {
    (void)context;
    if (code == 0x3046) return -1;
    return font ? 15 : 10;
}

static void sample_line(void *context, unsigned characters, int pixels) {
    DialogueFixture *fixture = context;
    assert(fixture->lines < 4);
    fixture->characters[fixture->lines] = characters;
    fixture->pixels[fixture->lines++] = pixels;
}

static void sample_page(void *context, unsigned rows) {
    DialogueFixture *fixture = context;
    assert(fixture->pages < 2);
    fixture->rows[fixture->pages++] = rows;
}

static void dialogue_samples(void) {
    const uint8_t message[] = {
        0x30,0x42, 0xff,0xff,0x04, 0x30,0x42, 0xff,0xff,0x05, 0x30,0x46, 0xff,0xff,0x06,
        0xff,0xff,0x00, 0x30,0x44, 0xff,0xff,0x02,
        0xff,0xff,0x07,1, 0x30,0x42, 0xff,0xff,0x00, 0x30,0x46, 0,0
    };
    DialogueFixture fixture = {0};
    unsigned flags = 0;
    assert(!orre_xd_japanese_dialogue_samples(message, sizeof message - 1, 0,
        sample_advance, sample_line, sample_page, &fixture, &flags));
    assert(fixture.lines == 0 && fixture.pages == 0);
    assert(orre_xd_japanese_dialogue_samples(message, sizeof message, 0,
        sample_advance, sample_line, sample_page, &fixture, &flags));
    assert(fixture.lines == 4 && fixture.pages == 2);
    assert(fixture.rows[0] == 2 && fixture.rows[1] == 2);
    assert(fixture.characters[0] == 2 && fixture.characters[1] == 1 &&
           fixture.characters[2] == 1 && fixture.characters[3] == 1);
    assert(fixture.pixels[0] == 20 && fixture.pixels[1] == 10 &&
           fixture.pixels[2] == 15 && fixture.pixels[3] == -1);
    assert(flags == (ORRE_XD_DIALOGUE_RUBY | ORRE_XD_DIALOGUE_OTHER_CONTROL));
}

static void official_layout_and_controls(void) {
    const uint8_t plain[] = {0,'A',0xff,0xff,0x13,0xff,0xff,0x34,0,0};
    const uint8_t styled[] = {0xff,0xff,0x07,1,0xff,0xff,0x34,0xff,0xff,0x09,7,
                              0xff,0xff,0x02,0x30,0x42,0xff,0xff,0x13,0,0};
    OrreXdControlDifference difference;
    assert(orre_xd_official_same_controls(plain, sizeof plain, styled, sizeof styled, &difference));
    const uint8_t move_type[] = {0xff,0xff,0x0d,0,0};
    const uint8_t no_controls[] = {0,65,0,0};
    assert(!orre_xd_official_same_controls(no_controls,sizeof no_controls,move_type,sizeof move_type,&difference));
    assert(orre_xd_official_move_type_difference(0x4f6d,0,&difference));
    assert(!orre_xd_official_move_type_difference(0x4f6d,1,&difference));
    assert(!orre_xd_official_move_type_difference(0x4f6e,0,&difference));
    difference.candidate[0x13] = 1;
    assert(!orre_xd_official_move_type_difference(0x4f6d,0,&difference));
    OrreXdJapaneseWidths measured;
    OrreXdTextBox box = {ORRE_TEXT_DIALOGUE, 10, 1};
    assert(orre_xd_official_layout(styled, sizeof styled, 0, width, box, &measured) == ORRE_XD_JP_OK);
    assert(measured.translated == 10 && !measured.line_over && !measured.estimate);
    box.width = 8;
    assert(orre_xd_official_layout(styled, sizeof styled, 0, width, box, &measured) == ORRE_XD_JP_OK);
    assert(measured.line_over == 2);
    const uint8_t missing[] = {0x30, 0x46, 0, 0};
    assert(orre_xd_official_layout(missing, sizeof missing, 0, width, box, &measured) == ORRE_XD_JP_GLYPH);
    uint64_t count[ORRE_XD_TEXT_CHOICES] = {0};
    char official, pack;
    assert(orre_xd_count_translation(&official, &pack, count) == &official);
    assert(orre_xd_count_translation(&official, NULL, count) == &official);
    assert(orre_xd_count_translation(NULL, &pack, count) == &pack);
    assert(!orre_xd_count_translation(NULL, NULL, count));
    assert(count[ORRE_XD_TEXT_OFFICIAL] == 2 && count[ORRE_XD_TEXT_PACK] == 1 && count[ORRE_XD_TEXT_ENGLISH] == 1);
}

static void scoped_layout(void) {
    const uint8_t box_en[] = {0,'A',0xff,0xff,0x34,0,0};
    const uint8_t box_ja[] = {0x30,0x42,0x30,0x44,0x30,0x42,0xff,0xff,0x34,0,0};
    OrreXdTextBox observed = {0}, box = {ORRE_TEXT_MENU, 195, 1};
    OrreXdJapaneseWidths measured;
    assert(orre_xd_japanese_layout(box_en, sizeof box_en, box_ja, sizeof box_ja, 1, width,
        box, &observed, &measured) == ORRE_XD_JP_WIDTH && measured.control_over == 27);
    observed = (OrreXdTextBox){0};
    const OrreXdBoxDigits two_digits = {1, 12, 2, 16};
    assert(orre_xd_japanese_layout_box_digits(box_en, sizeof box_en, box_ja, sizeof box_ja, 1, width,
        box, &observed, &measured, two_digits) == ORRE_XD_JP_OK && measured.expanded == 42 && measured.estimate == 222);
    box.width = 41;
    assert(orre_xd_japanese_layout_box_digits(box_en, sizeof box_en, box_ja, sizeof box_ja, 1, width,
        box, &observed, &measured, two_digits) == ORRE_XD_JP_WIDTH);
    box.width = 195;
    const OrreXdBoxDigits six_digits = {1, 36, 6, 16};
    assert(orre_xd_japanese_layout_box_digits(box_en, sizeof box_en, box_ja, sizeof box_ja, 1, width,
        box, &observed, &measured, six_digits) == ORRE_XD_JP_WIDTH && measured.storage_over == 2);

    uint8_t message[124] = {0}, wrapped[127];
    for (unsigned i = 0; i < 61; ++i) {
        message[2 * i] = 0x30;
        message[2 * i + 1] = i == 54 ? 0x01 : i == 0 ? 0x44 : 0x42;
    }
    const uint8_t original[] = {0x30,0x42,0,0};
    box = (OrreXdTextBox){ORRE_TEXT_DIALOGUE, 535, 2};
    assert(orre_xd_japanese_layout(original, sizeof original, message, sizeof message, 0, dialogue_width,
        box, &observed, &measured) == ORRE_XD_JP_WIDTH && measured.translated == 605);
    assert(orre_xd_japanese_wrap_dialogue(message, sizeof message, 0, dialogue_width, box, wrapped, sizeof wrapped) == sizeof wrapped);
    // Avoid the punctuation at the beginning of the new line even though it fits at the bound.
    assert(!memcmp(message, wrapped, 106) && wrapped[106] == 0xff && wrapped[107] == 0xff && wrapped[108] == 0x00);
    assert(!memcmp(message + 106, wrapped + 109, sizeof message - 106));
    assert(orre_xd_japanese_layout(original, sizeof original, wrapped, sizeof wrapped, 0, dialogue_width,
        box, &observed, &measured) == ORRE_XD_JP_OK && measured.lines == 2 && measured.translated == 525);
    box.lines = 1;
    assert(!orre_xd_japanese_wrap_dialogue(message, sizeof message, 0, dialogue_width, box, wrapped, sizeof wrapped));
    box.lines = 2;
    box.kind = ORRE_TEXT_UNKNOWN;
    assert(!orre_xd_japanese_wrap_dialogue(message, sizeof message, 0, dialogue_width, box, wrapped, sizeof wrapped));
}

static void official_font_after_rejections(void) {
    OrreDiscReader disc = {.official = 1};
    enum { Rejected = OrreXdFontSourceCapacity + 3, Spacing = 0x220, Wide = 65, Tall = 66 };
    orre_write_be32(disc.disk + 0x420, 0x600);
    uint8_t *dol = disc.disk + 0x600;
    orre_write_be32(dol + 10 * 4, 0x100);
    orre_write_be32(dol + 0x90 + 10 * 4, Rejected * Spacing + 4096);
    for (unsigned j = 0; j < Rejected; ++j) {
        uint8_t *raw = dol + 0x100 + j * Spacing;
        raw[1] = 64;
        orre_write_be32(raw + 4, 16 + 64 * 8);
        for (unsigned i = 0; i < 5; ++i) {
            uint8_t *entry = raw + 16 + i * 8;
            entry[0] = 0x30;
            entry[1] = i == 4 ? 0x40 : (uint8_t)(0x42 + i);
            entry[2] = entry[3] = 1;
        }
    }
    uint8_t *block = dol + 0x100 + Rejected * Spacing;
    block[2] = Wide;
    block[3] = Tall;
    block[9] = 1;
    block[11] = 7;
    orre_write_be32(block + 12, 24);
    block[24] = 0x30;
    block[25] = 0x42;
    block[26] = Wide;
    block[27] = Tall;
    OrreXdJapaneseFonts actual = {0};
    assert(orre_xd_japanese_fonts_read(&disc, NULL, NULL, &actual));
    assert(actual.found[0] == 1 && !actual.found[1] && actual.adopted_sources == 1);
    assert(actual.sources_omitted >= 3);
    const OrreXdFontSource *found = NULL;
    for (size_t i = 0; i < actual.source_count; ++i)
        if (actual.sources[i].used[0]) found = &actual.sources[i];
    assert(found && found->first_code == 0x3042 && found->cell_width == Wide &&
           found->cell_height == Tall && found->format == 7);
    orre_xd_japanese_fonts_free(&actual);
}

static void spaces_in_large_banks(void) {
    enum { BankCount = 6, GlyphCount = 400, BankSize = 8 + 16 + GlyphCount * 9 };
    OrreDiscReader disc = {0};
    uint16_t keys[BankCount * 2];
    orre_write_be32(disc.disk + 0x420, 0x600);
    orre_write_be32(disc.disk + 0x600 + 7 * 4, 0x100);
    orre_write_be32(disc.disk + 0x600 + 0x90 + 7 * 4, BankCount * BankSize);
    for (unsigned i = 0; i < BankCount; ++i) {
        uint8_t *block = disc.disk + 0x700 + i * BankSize;
        block[1] = i % 2;
        block[2] = block[3] = 16;
        orre_write_be32(block + 4, i + 1 < BankCount ? BankSize : 0);
        block[8] = GlyphCount >> 8;
        block[9] = GlyphCount & 255;
        orre_write_be32(block + 12, 16 + GlyphCount * 8);
        for (unsigned j = 0; j < GlyphCount; ++j) {
            unsigned code = 0x4000 + i * GlyphCount + j;
            uint8_t *entry = block + 24 + j * 8;
            if (j == 4 || j == 210) {
                code = j == 4 ? 0x20 : 0x3000; // Deliberately out of order, with no image.
                entry[2] = 8;
                orre_write_be32(entry + 4, 0xffffff);
            } else {
                entry[2] = entry[3] = 1;
                orre_write_be32(entry + 4, j);
            }
            entry[0] = code >> 8;
            entry[1] = code & 255;
        }
        keys[i * 2] = 0x4000 + i * GlyphCount + 3;
        keys[i * 2 + 1] = 0x4000 + i * GlyphCount + 211;
    }
    const uint16_t *required[] = {keys, keys};
    const size_t counts[] = {BankCount * 2, BankCount * 2};
    OrreXdJapaneseFonts actual = {0};
    assert(orre_xd_japanese_fonts_read(&disc, required, counts, &actual));
    assert(actual.found[0] == BankCount * 2 && actual.found[1] == BankCount * 2);
    assert(actual.source_count == BankCount);
    for (size_t i = 0; i < actual.source_count; ++i) {
        assert(actual.sources[i].entries == GlyphCount && actual.sources[i].blank == 2);
        assert(!actual.sources[i].rejection);
    }
    orre_xd_japanese_fonts_free(&actual);
    disc.official = 1;
    const size_t all[2] = {0, 0};
    assert(orre_xd_japanese_fonts_read(&disc, NULL, all, &actual));
    assert(actual.found[0] >= 398 && actual.found[1] >= 398 && actual.adopted_sources == BankCount);
    orre_xd_japanese_fonts_free(&actual);
    disc.official = 0;
    disc.disk[0x700 + 24 + 300 * 8 + 3] = 65;
    assert(orre_xd_japanese_fonts_read(&disc, required, counts, &actual));
    assert(actual.found[0] == BankCount * 2 - 2 && actual.found[1] == BankCount * 2 - 2);
    assert(actual.sources[0].rejection == OrreXdFontBankDimensions);
    orre_xd_japanese_fonts_free(&actual);
}

static void official_reflow(void) {
    const uint8_t two_lines[] = {0,'A',0,'B',0xff,0xff,0,0x30,0x42,0,0};
    assert(orre_xd_official_label_rows(two_lines,sizeof two_lines,0,width) == ((UINT64_C(10) << 16) | 12));
    const uint32_t one = orre_xd_label_vertical(43, 18, 3, 1);
    const uint32_t two = orre_xd_label_vertical(43, 18, 3, 2);
    const double one_margin = (43 - (one >> 16)) / 2.0;
    const double two_margin = (43 - ((two >> 16) + (two & 0xffff)) / 2.0) / 2.0;
    assert(one_margin == 12.5 && 43 - one_margin - 18 == one_margin);
    assert(two_margin == 2 && 43 - two_margin - 18 - 21 == two_margin);
    assert(orre_xd_label_vertical(43, 18, 14, 2) == two);
    assert(!orre_xd_official_label_rows(two_lines,sizeof two_lines-2,0,width));
    const uint8_t ruby_page[] = {0,'A',0,'B',0xff,0xff,4,0x30,0x42,0xff,0xff,5,
        0x30,0x44,0xff,0xff,6,0xff,0xff,3,0,'C',0,0};
    const uint8_t wrapped[] = {0,'A',0,'B',0xff,0xff,0,0xff,0xff,4,0x30,0x42,0xff,0xff,5,
        0x30,0x44,0xff,0xff,6,0xff,0xff,3,0,'C',0,0};
    uint8_t output[64];
    unsigned spacing;
    OrreXdTextBox box = {ORRE_TEXT_DIALOGUE, 16, 2};
    assert(orre_xd_official_reflow(ruby_page,sizeof ruby_page,0,width,box,output,sizeof output,&spacing) == sizeof wrapped);
    assert(!spacing && !memcmp(output,wrapped,sizeof wrapped));
    OrreXdJapaneseWidths layout;
    assert(orre_xd_official_layout(output,sizeof wrapped,0,width,box,&layout) == ORRE_XD_JP_OK);
    assert(!layout.line_over && layout.lines == 2);
    const uint8_t line[] = {0x30,0x42,0x30,0x44,0x30,0x4a,0x30,0x4b,0,0};
    box.width = 35;
    box.lines = 1;
    assert(!orre_xd_official_reflow(line,sizeof line,0,width,box,output,sizeof output,&spacing) && spacing == 2);
    box.lines = 2;
    assert(orre_xd_official_reflow(line,sizeof line,0,width,box,output,sizeof output,&spacing) == sizeof line + 3 && !spacing);
    const uint8_t uneven[] = {0x30,0x42,0x30,0x44,0xff,0xff,0,0x30,0x4a,0x30,0x4b,
        0x30,0x4d,0x30,0x4f,0x30,0x50,0,0};
    box.width = 40;
    const size_t repacked = orre_xd_official_reflow(uneven,sizeof uneven,0,width,box,output,sizeof output,&spacing);
    assert(repacked == sizeof uneven && !spacing && output[4] != 0xff && output[8] == 0xff);
    box.kind = ORRE_TEXT_BUTTON;
    assert(!orre_xd_official_reflow(line,sizeof line,0,width,box,output,sizeof output,&spacing) && !spacing);
}

static void trainer_name_table(void) {
    uint8_t english[0x20 + 2 * 0x38] = {0};
    uint8_t japanese[sizeof english + 4] = {0};
    memcpy(english, "DECK", 4);
    orre_write_be32(english+4, sizeof english);
    memcpy(english+0x10, "DTNR", 4);
    orre_write_be32(english+0x14, sizeof english - 0x10);
    orre_write_be32(english+0x18, 2);
    english[0x20 + 0x38 + 5] = 3;
    english[0x20 + 0x38 + 7] = 17;
    memcpy(japanese, english, sizeof english);
    japanese[0x20 + 0x38 + 7] = 35;
    assert(orre_xd_trainer_name_key(english,sizeof english,japanese,sizeof japanese,1,17) == 35);
    assert(!orre_xd_trainer_name_key(english,sizeof english,japanese,sizeof japanese,1,18));
    assert(!orre_xd_trainer_name_key(english,sizeof english,japanese,sizeof japanese,2,17));
    japanese[0x20 + 0x38 + 5] = 4;
    assert(!orre_xd_trainer_name_key(english,sizeof english,japanese,sizeof japanese,1,17));
    const uint8_t valid[] = {0x30,0x42,0x30,0x44,0,0};
    const uint8_t control[] = {0xff,0xff,0,0};
    assert(orre_xd_plain_name(valid,sizeof valid,2));
    assert(!orre_xd_plain_name(valid,sizeof valid,1));
    assert(!orre_xd_plain_name(control,sizeof control,2));
}

static void title_image_pair(void) {
    OrreDiscReader us = {0}, jp = {0};
    fsys(&us, 5, "sample");
    fsys(&jp, 6, "sample");
    us.fsys[0x100] = 1;
    jp.fsys[0x100] = 2;
    uint8_t *english;
    size_t english_size, japanese_size;
    uint8_t *japanese = orre_xd_paired_member(&jp, &us, "fixture_font.fsys", 5, &english,
                                               &english_size, &japanese_size);
    assert(japanese && english && english_size == 0x100 && japanese_size == 0x100);
    assert(*japanese == 2 && *english == 1);
    free(english);
    free(japanese);
    jp.fsys[0x90] = 'w';
    assert(!orre_xd_paired_member(&jp, &us, "fixture_font.fsys", 5, &english, &english_size, &japanese_size));
}

static void title_images(void) {
    uint8_t english[0x300] = {0}, japanese[sizeof english], live[sizeof english];
    OrreXdTitleImageReport report;
    orre_write_be32(english+0x30, 20);
    orre_write_be32(english+0x34, 0x200-0x38);
    english[0x43] = 7;
    orre_write_be32(english+0x50, 0x20);
    english[0x61] = 4;
    english[0x63] = 4;
    english[0x64] = 4;
    english[0x65] = 1;
    orre_write_be32(english+0x68, 0x44);
    orre_write_be32(english+0x88, 0x80);
    orre_write_be32(english+0xac, 0x20);
    memset(english+0xe0, 0x12, 0x20);
    orre_write_be32(english+0x200, 32);
    orre_write_be32(english+0x204, 0xa0);
    orre_write_be32(english+0x208, 0x25);
    orre_write_be32(english+0x20c, 1);
    orre_write_be32(english+0x210, 0x20);
    english[0x228] = 0x40;
    orre_write_be32(english+0x28c, 7);
    orre_write_be32(english+0x290, 1024);
    orre_write_be32(english+0x29c, 1024);
    memcpy(japanese, english, sizeof japanese);
    memcpy(live, english, sizeof live);
    memset(japanese+0xe0, 0x34, 0x80);
    japanese[0x43] = 15;
    orre_write_be32(japanese+0x28c, 15);
    orre_write_be32(japanese+0x208, 0x2a);
    assert(orre_xd_title_images(live,sizeof live,english,sizeof english,japanese,sizeof japanese,&report) == ORRE_TITLE_IMAGE_OK);
    assert(report.replaced == 1 && report.english[0].matched_id == 15 && report.japanese[0].shape == 0x2a);
    assert(!memcmp(live,english,0xe0) && live[0xe0] == 0x34 && live[0xff] == 0x34);
    memcpy(live, english, sizeof live);
    japanese[0x61] = japanese[0x63] = 8;
    orre_write_be32(japanese+0xac, 0x80);
    orre_write_be32(japanese+0x290, 512);
    orre_write_be32(japanese+0x29c, 512);
    japanese[0x150] = 0x41;
    assert(orre_xd_title_images(live,sizeof live,english,sizeof english,japanese,sizeof japanese,&report) == ORRE_TITLE_IMAGE_OK);
    assert(report.replaced == 1 && live[0xe0] == 0x34 && live[0xfc] == 0x41);
    memcpy(live, english, sizeof live);
    orre_write_be32(japanese+0x2a0, 9);
    assert(orre_xd_title_images(live,sizeof live,english,sizeof english,japanese,sizeof japanese,&report) == ORRE_TITLE_IMAGE_OK);
    assert(!report.replaced && report.english[0].result == ORRE_TITLE_MATCH_NONE && !memcmp(live,english,sizeof live));
    assert(orre_xd_title_images(live,sizeof live,english,sizeof english,japanese,0x70,&report) == ORRE_TITLE_IMAGE_COUNT);
    assert(!report.replaced && report.english_count == 1 && report.english[0].id == 7);

    memcpy(japanese, english, sizeof japanese);
    memcpy(live, english, sizeof live);
    // Same ID and size, different local payload address and fill transform.
    orre_write_be32(japanese+0x88, 0xa0);
    memset(japanese+0x100, 0x56, 0x20);
    orre_write_be32(japanese+0x290, 768);
    assert(orre_xd_title_images(live,sizeof live,english,sizeof english,japanese,sizeof japanese,&report) == ORRE_TITLE_IMAGE_OK);
    assert(report.replaced == 1 && report.english[0].result == ORRE_TITLE_MATCH_REPLACED);
    assert(live[0xe0] == 0x56 && live[0xff] == 0x56 && orre_read_be32(live+0x290) == 1024);

    memcpy(live, english, sizeof live);
    japanese[0x61] = japanese[0x63] = 8;
    orre_write_be32(japanese+0xac, 0x80);
    assert(orre_xd_title_images(live,sizeof live,english,sizeof english,japanese,sizeof japanese,&report) == ORRE_TITLE_IMAGE_OK);
    assert(report.replaced == 1 && report.english[0].result == ORRE_TITLE_MATCH_SHAPE);
    assert(live[0x61] == 8 && live[0x100] == 0x56 && orre_read_be32(live+0x290) == 768);

    memcpy(live, english, sizeof live);
    orre_write_be32(japanese+0x204, 0xa8);
    assert(orre_xd_title_images(live,sizeof live,english,sizeof english,japanese,sizeof japanese,&report) == ORRE_TITLE_IMAGE_OK);
    assert(report.replaced == 1 && report.english[0].result == ORRE_TITLE_MATCH_ARCHIVE);
    assert(!memcmp(live,japanese,sizeof live));

    memcpy(live, english, sizeof live);
    japanese[0x10] = 1; // Different timeline header, so resize the payload to the original shape.
    japanese[0x63] = 16;
    orre_write_be32(japanese + 0xac, 0x100);
    assert(orre_xd_title_images(live,sizeof live,english,sizeof english,japanese,sizeof japanese,&report) == ORRE_TITLE_IMAGE_OK);
    assert(report.replaced == 1 && report.english[0].result == ORRE_TITLE_MATCH_RESIZED);
    assert(live[0x61] == 4 && live[0x63] == 4 && live[0xe0] == 0x56);
    assert(orre_read_be32(live + 0x290) == 1024);
    memcpy(live, english, sizeof live);
    orre_write_be32(japanese + 0x88, 0x10000);
    assert(orre_xd_title_images(live,sizeof live,english,sizeof english,japanese,sizeof japanese,&report) == ORRE_TITLE_IMAGE_OK);
    assert(!report.replaced && report.english[0].result == ORRE_TITLE_MATCH_PAYLOAD);
    assert(!memcmp(live,english,sizeof live));

}

int main(void) {
    official_lookup();
    dialogue_samples();
    official_layout_and_controls();
    official_reflow();
    trainer_name_table();
    title_image_pair();
    title_images();
    scoped_layout();
    static const uint8_t en[] = {0,'X',0,'Y',0xff,0xff,0x20,0,'Z',0,'W',0,0};
    static const uint8_t ja[] = {0x30,0x42,0xff,0xff,0x20,0x30,0x44,0,0};
    static const uint8_t wide[] = {0x30,0x42,0x30,0x44,0xff,0xff,0x20,0,0};
    static const uint8_t changed[] = {0x30,0x42,0xff,0xff,0x21,0x30,0x44,0,0};
    static const uint8_t missing[] = {0x30,0x46,0xff,0xff,0x20,0x30,0x44,0,0};
    assert(orre_xd_japanese_payload_size(ja,sizeof ja) == sizeof ja - 2);
    assert(!orre_xd_japanese_payload_size(ja,sizeof ja-1));
    assert(orre_xd_japanese_fit(en,sizeof en,ja,sizeof ja,0,width) == ORRE_XD_JP_OK);
    OrreXdJapaneseWidths widths;
    assert(orre_xd_japanese_measure(en,sizeof en,wide,sizeof wide,0,width,&widths) == ORRE_XD_JP_WIDTH);
    assert(widths.original == 24 && widths.translated == 20 && !widths.line_over && widths.control_over == 8);
    assert(orre_xd_japanese_fit(en,sizeof en,changed,sizeof changed,0,width) == ORRE_XD_JP_CONTROL);
    assert(orre_xd_japanese_fit(en,sizeof en,missing,sizeof missing,0,width) == ORRE_XD_JP_GLYPH);
    assert(orre_xd_japanese_fit(missing,sizeof missing,ja,sizeof ja,0,width) == ORRE_XD_JP_ORIGINAL_GLYPH);
    uint8_t short_label[30] = {0}, wider_label[34] = {0}, translated_label[20] = {0};
    for (unsigned i = 0; i < 16; ++i) {
        wider_label[i * 2 + 1] = 'A';
        if (i < 14) short_label[i * 2 + 1] = 'A';
        if (i < 9) { translated_label[i * 2] = 0x30; translated_label[i * 2 + 1] = 0x42; }
    }
    OrreXdTextBox observed = {0};
    OrreXdTextBox measured = {ORRE_TEXT_MENU, 96, 1};
    assert(orre_xd_japanese_layout(short_label, sizeof short_label, translated_label, sizeof translated_label,
                                  1, width, measured, &observed, &widths) == ORRE_XD_JP_OK);
    assert(widths.original == 84 && widths.translated == 90 && widths.limit == 96 && widths.legacy_over);
    measured.width = 88;
    assert(orre_xd_japanese_layout(short_label, sizeof short_label, translated_label, sizeof translated_label,
                                  1, width, measured, &observed, &widths) == ORRE_XD_JP_WIDTH && widths.line_over == 2);
    assert(orre_xd_japanese_layout(wider_label, sizeof wider_label, translated_label, sizeof translated_label,
                                  1, width, (OrreXdTextBox){0}, &observed, &widths) == ORRE_XD_JP_OK);
    assert(orre_xd_japanese_layout(short_label, sizeof short_label, translated_label, sizeof translated_label,
                                  1, width, (OrreXdTextBox){0}, &observed, &widths) == ORRE_XD_JP_OK && widths.limit == 96);
    assert(orre_xd_japanese_layout(en, sizeof en, ja, sizeof ja, 0, width,
        (OrreXdTextBox){ORRE_TEXT_DIALOGUE, 128, 2}, &observed, &widths) == ORRE_XD_JP_WIDTH);
    assert(widths.control_over > 0 && !widths.line_over);
    static const uint8_t two_lines[] = {0x30,0x42,0xff,0xff,0x01,0x30,0x44,0,0};
    assert(orre_xd_japanese_layout(short_label, sizeof short_label, two_lines, sizeof two_lines, 1, width,
        (OrreXdTextBox){ORRE_TEXT_BUTTON, 96, 1}, &observed, &widths) == ORRE_XD_JP_WIDTH && widths.line_count_over == 1);

    uint8_t original_70[16] = {0}, translation_72[26] = {0}, translation_82[28] = {0};
    for (unsigned i = 0; i < 7; ++i) {
        original_70[i * 2] = 0x30;
        original_70[i * 2 + 1] = 0x42;
    }
    for (unsigned i = 0; i < 12; ++i) {
        translation_72[i * 2 + 1] = 'A';
        translation_82[i * 2 + 1] = 'A';
    }
    translation_82[24] = 0x30;
    translation_82[25] = 0x42;
    OrreXdTextBox fallback_observed = {0};
    assert(orre_xd_japanese_layout(original_70, sizeof original_70, translation_72, sizeof translation_72, 1, width,
        (OrreXdTextBox){0}, &fallback_observed, &widths) == ORRE_XD_JP_OK &&
        widths.limit == 70 && widths.translated == 72 && widths.margin == 2);
    assert(orre_xd_japanese_layout(original_70, sizeof original_70, translation_72, sizeof translation_72, 1, width,
        (OrreXdTextBox){ORRE_TEXT_BUTTON, 70, 1}, &fallback_observed, &widths) == ORRE_XD_JP_WIDTH && !widths.margin);
    assert(orre_xd_japanese_layout(original_70, sizeof original_70, translation_82, sizeof translation_82, 1, width,
        (OrreXdTextBox){0}, &fallback_observed, &widths) == ORRE_XD_JP_WIDTH && !widths.margin);

    static const uint8_t quote[] = {0x30,0x0c,0x30,0x42,0x30,0x0d,0,0};
    static const uint8_t zero_width[] = {0x30,0x48,0,0};
    assert(orre_xd_japanese_layout(short_label, sizeof short_label, quote, sizeof quote, 1, width,
        (OrreXdTextBox){ORRE_TEXT_DIALOGUE, 35, 1}, &observed, &widths) == ORRE_XD_JP_OK &&
        widths.translated == 30);
    assert(orre_xd_japanese_layout(short_label, sizeof short_label, zero_width, sizeof zero_width, 1, width,
        (OrreXdTextBox){ORRE_TEXT_DIALOGUE, 35, 1}, &observed, &widths) == ORRE_XD_JP_GLYPH);

    OrreDiscReader disc = {0};
    static const uint8_t image[] = {0x11,0x23};
    const OrreXdFontGlyph glyphs[] = {
        {0x3042, 2, 2, -1, image, sizeof image}, {0x3044, 2, 2, 0, image, sizeof image},
        {0x3046, 2, 2, 0, image, sizeof image}, {0x3048, 2, 2, 0, image, sizeof image},
        {0x304a, 2, 2, 0, image, sizeof image},
    };
    const uint16_t keys[] = {0x3042, 0x3044, 0x3046, 0x3048, 0x304a};
    OrreXdFontBank block = {0};
    OrreXdFontCell cell = {0,16,16};
    assert(orre_xd_font_bank_build(cell,keys,1,glyphs,2,&block) == ORRE_XD_FONT_BANK_OK);
    orre_write_be32(disc.disk+0x420, 0x600);
    orre_write_be32(disc.disk+0x600+7*4, 0x100);
    orre_write_be32(disc.disk+0x600+0x90+7*4, (uint32_t)block.size);
    memcpy(disc.disk+0x700,block.bytes,block.size);
    OrreXdJapaneseFonts actual = {.bank = {block}};
    orre_xd_japanese_fonts_free(&actual);

    cell.id = 4;
    block = (OrreXdFontBank){0};
    assert(orre_xd_font_bank_build(cell,keys+1,4,glyphs,5,&block) == ORRE_XD_FONT_BANK_OK);
    memcpy(disc.fsys,"FSYS",4);
    orre_write_be32(disc.fsys+12,1);
    orre_write_be32(disc.fsys+24,0x40);
    orre_write_be32(disc.fsys+0x40,0x44);
    orre_write_be32(disc.fsys+0x44,0x48);
    orre_write_be32(disc.fsys+0x48+4,0x80);
    orre_write_be32(disc.fsys+0x48+8,(uint32_t)block.size);
    orre_write_be32(disc.fsys+0x48+12,0x80000000);
    orre_write_be32(disc.fsys+0x48+32,6);
    uint8_t *payload = disc.fsys+0x80;
    memcpy(payload,"LZSS",4);
    orre_write_be32(payload+4,(uint32_t)block.size);
    size_t stored = 16;
    for (size_t i = 0; i < block.size; i += 8) {
        payload[stored++] = 0xff;
        size_t n = block.size-i < 8 ? block.size-i : 8;
        memcpy(payload+stored,block.bytes+i,n);
        stored += n;
    }
    orre_write_be32(disc.fsys+0x48+20,(uint32_t)stored);
    actual.bank[0] = block;
    orre_xd_japanese_fonts_free(&actual);
    const uint16_t *required[] = {keys,keys};
    const size_t counts[] = {5,5};
    assert(orre_xd_japanese_fonts_read(&disc,required,counts,&actual));
    assert(actual.found[0] == 5 && actual.found[1] == 5);
    assert(actual.bank[0].bytes[8+16+2] == 2 && actual.bank[0].bytes[8+16+4] == 0xff);
    orre_xd_japanese_fonts_free(&actual);
    disc.official = 1;
    payload[17 + 1] = 1; // First literal run contains the low byte of the packed font ID.
    assert(orre_xd_japanese_fonts_read(&disc, NULL, NULL, &actual));
    int saw_fsys = 0;
    for (size_t i = 0; i < actual.source_count; ++i)
        if (actual.sources[i].member == 0 && actual.sources[i].used[1]) saw_fsys = 1;
    assert(saw_fsys);
    orre_xd_japanese_fonts_free(&actual);
    disc.official = 0;
    disc.common = 1;
    memset(payload, 0, sizeof disc.fsys - 0x80);
    block = (OrreXdFontBank){0};
    cell.id = 1;
    assert(orre_xd_font_bank_build(cell,keys+1,3,glyphs,5,&block) == ORRE_XD_FONT_BANK_OK);
    // A shared REL bank in a data section, separate from type-6 font resources.
    orre_write_be32(payload, 123);
    orre_write_be32(payload+0x0c, 2);
    orre_write_be32(payload+0x10, 0x40);
    orre_write_be32(payload+0x1c, 1);
    orre_write_be32(payload+0x48, 0x50);
    orre_write_be32(payload+0x4c, (uint32_t)(4+block.size));
    memcpy(payload+0x54, block.bytes, block.size);
    orre_write_be32(disc.fsys+0x48+8, (uint32_t)(0x54+block.size));
    orre_write_be32(disc.fsys+0x48+12, 0);
    orre_write_be32(disc.fsys+0x48+32, 0);
    actual.bank[0] = block;
    orre_xd_japanese_fonts_free(&actual);
    assert(orre_xd_japanese_fonts_read(&disc,required,counts,&actual));
    assert(actual.found[0] == 4 && actual.found[1] == 4);
    assert(actual.missing_count[0] == 1 && actual.missing_codes[0][0] == keys[4]);
    assert(actual.missing_count[1] == 1 && actual.missing_codes[1][0] == keys[4]);
    assert(actual.source_count == 2);
    const OrreXdFontSource *shared = &actual.sources[1];
    assert(!strcmp(shared->file,"common.fsys") && shared->entry == 1 && shared->member == 0);
    assert(shared->section == 1 && shared->offset == 4 && shared->bank == 1);
    assert(shared->used[0] == 3 && shared->used[1] == 3);
    orre_xd_japanese_fonts_free(&actual);
    orre_write_be32(payload+0x4c, (uint32_t)sizeof disc.fsys);
    assert(orre_xd_japanese_fonts_read(&disc,required,counts,&actual));
    assert(actual.found[0] == 1 && actual.found[1] == 1 && actual.source_count == 1);
    assert(actual.missing_count[0] == 4 && actual.missing_count[1] == 4);
    orre_xd_japanese_fonts_free(&actual);
    // Named Japanese retail resource can live after another member. Bit 1 is a REL file-offset flag.
    const size_t rel_size = orre_read_be32(disc.fsys+0x48+8);
    orre_write_be32(payload+0x48, 0x52);
    orre_write_be32(payload+0x4c, (uint32_t)(rel_size-0x50));
    memmove(disc.fsys+0xc0, payload, rel_size);
    memset(disc.fsys+0x40, 0, 0x80);
    orre_write_be32(disc.fsys+12,2);
    orre_write_be32(disc.fsys+0x40,0x60);
    orre_write_be32(disc.fsys+0x60,0x68);
    orre_write_be32(disc.fsys+0x64,0x90);
    orre_write_be32(disc.fsys+0x90+4,0xc0);
    orre_write_be32(disc.fsys+0x90+8,(uint32_t)rel_size);
    orre_write_be32(disc.fsys+0x90+0x24,0x1d0);
    memcpy(disc.fsys+0x1d0,"common_rel",11);
    assert(orre_xd_japanese_fonts_read(&disc,required,counts,&actual));
    assert(actual.shared_rel_named && actual.shared_rel_member == 1);
    assert(actual.found[1] == 4 && actual.sources[1].member == 1);
    assert(actual.registered_entries[1] == 3);
    orre_xd_japanese_fonts_free(&actual);
    disc.official = 1;
    assert(orre_xd_japanese_fonts_read(&disc, NULL, NULL, &actual));
    assert(actual.shared_rel_named && actual.adopted_sources && actual.found[1] == 3);
    orre_xd_japanese_fonts_free(&actual);
    disc.official = 0;
    const OrreXdFontLocation locations[] = {
        {.source = {.file = "common.fsys", .member = 1, .section = 1, .bank = 1, .offset = 4}, .glyphs = 3},
        {.source = {.file = "common.fsys", .member = 1, .section = 1, .bank = 1, .offset = 4}, .glyphs = 6},
    };
    assert(orre_xd_japanese_fonts_read_locations(&disc, required, counts, locations, 2, &actual));
    assert(actual.locations_expected == 2 && actual.locations_validated == 1 && actual.found[1] == 4);
    orre_xd_japanese_fonts_free(&actual);
    spaces_in_large_banks();
    official_font_after_rejections();
    puts("PASS: XD Japanese DOL/FSYS/REL origins and glyphs, official fallback, control fidelity, and widths");
}

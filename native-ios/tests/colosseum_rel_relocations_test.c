#include "colosseum_rel_layout.h"
#include "guest_access.h"

#include <assert.h>
#include <string.h>

enum { FILE_SIZE = 0x100, IMPORTS = 0x90, DOL_STREAM = 0xa8, SELF_STREAM = 0xc0, OTHER_STREAM = 0xe0 };

static const OrreGc6e01RelSection local_sections[] = {
    {0, 0}, {0x6d, 16}, {0x7c, 16}, {0, 32}
};
static const OrreGc6e01RelSection other_sections[] = {
    {0, 0}, {0x6d, 12}, {0, 16}
};
const OrreGc6e01RelLayout orre_gc6e01_rel_layouts[] = {
    {7, 0x81c03000, FILE_SIZE, 0x81c03100, 32, local_sections, 4, {0x81c0306c, 0x81c03070, 0x81c03074}, {0}},
    {8, 0x81c04000, 0x100, 0x81c04100, 16, other_sections, 3, {0x81c0406c, 0x81c04070, 0x81c04074}, {0}},
};
const size_t orre_gc6e01_rel_layout_count = sizeof(orre_gc6e01_rel_layouts) / sizeof(orre_gc6e01_rel_layouts[0]);
static const OrreGc6e01DolRange dol[] = {{0x80001000, 0x40}, {0x803ff000, 0x1000}};

static void record(unsigned char *where, uint32_t offset, unsigned type, unsigned section, uint32_t addend) {
    orre_write_be32(where, offset << 16 | type << 8 | section);
    orre_write_be32(where + 4, addend);
}

static void make_image(unsigned char image[FILE_SIZE]) {
    const OrreGc6e01RelLayout *layout = orre_gc6e01_rel_layouts;
    memset(image, 0, FILE_SIZE);
    orre_write_be32(image, layout->id);
    orre_write_be32(image + 0x0c, (uint32_t)layout->section_count);
    orre_write_be32(image + 0x10, 0x4c);
    orre_write_be32(image + 0x1c, 3);
    orre_write_be32(image + 0x20, layout->bss_size);
    orre_write_be32(image + 0x24, DOL_STREAM);
    orre_write_be32(image + 0x28, IMPORTS);
    orre_write_be32(image + 0x2c, 24);
    for (unsigned i = 0; i < 3; ++i) {
        image[0x30 + i] = 1;
        orre_write_be32(image + 0x34 + i * 4, i * 4);
    }
    for (size_t i = 0; i < layout->section_count; ++i) {
        orre_write_be32(image + 0x4c + i * 8, layout->sections[i].raw_offset);
        orre_write_be32(image + 0x50 + i * 8, layout->sections[i].size);
    }
    /* 宣言順とストリームの位置順は独立。宛先にはBSSも使う。 */
    orre_write_be32(image + IMPORTS, 8);
    orre_write_be32(image + IMPORTS + 4, OTHER_STREAM);
    orre_write_be32(image + IMPORTS + 12, DOL_STREAM);
    orre_write_be32(image + IMPORTS + 16, 7);
    orre_write_be32(image + IMPORTS + 20, SELF_STREAM);
    record(image + DOL_STREAM, 0, 202, 1, 0);
    record(image + DOL_STREAM + 8, 12, 1, 0, 0x803ff020);
    record(image + DOL_STREAM + 16, 0, 203, 0, 0);
    record(image + SELF_STREAM, 0, 202, 2, 0);
    record(image + SELF_STREAM + 8, 14, 4, 1, 16);
    record(image + SELF_STREAM + 16, 2, 201, 0, 0);
    record(image + SELF_STREAM + 24, 0, 203, 0, 0);
    record(image + OTHER_STREAM, 0, 202, 3, 0);
    record(image + OTHER_STREAM + 8, 28, 1, 1, 8);
    record(image + OTHER_STREAM + 16, 4, 0, 0, 0);
    record(image + OTHER_STREAM + 24, 0, 203, 0, 0);
}

static void expect(const unsigned char image[FILE_SIZE], size_t size, int accepted) {
    unsigned char before[FILE_SIZE];
    memcpy(before, image, sizeof(before));
    assert(orre_gc6e01_rel_relocations_valid(orre_gc6e01_rel_layouts, image, size, dol, 2) == accepted);
    assert(memcmp(before, image, sizeof(before)) == 0);
}

int main(void) {
    unsigned char image[FILE_SIZE];
    make_image(image);
    expect(image, FILE_SIZE, 1);
    expect(image, FILE_SIZE - 1, 0);
    assert(!orre_gc6e01_rel_relocations_valid(orre_gc6e01_rel_layouts, image, FILE_SIZE, NULL, 0));
    assert(!orre_gc6e01_rel_relocations_valid(orre_gc6e01_rel_layouts, image, FILE_SIZE, NULL, 2));
    static const struct { size_t at; uint32_t value; } invalid[] = {
        {0x24, 0x80}, {0x28, 0x80}, {0x2c, 32}, {IMPORTS, 99}, {IMPORTS, 7},
        {IMPORTS + 4, SELF_STREAM}, {IMPORTS + 4, IMPORTS + 8},
        {IMPORTS + 4, FILE_SIZE - 4}, {IMPORTS + 4, OTHER_STREAM - 4},
        {IMPORTS + 4, OTHER_STREAM + 1}, {IMPORTS + 4, UINT32_MAX},
        {DOL_STREAM, 0x0000caff}, {DOL_STREAM, 0x0000c900},
        {DOL_STREAM + 8, 0x000d0100}, {DOL_STREAM + 12, 0x80400000},
        {DOL_STREAM + 16, 0x0000c900}, {SELF_STREAM, 0x0000ca00},
        {SELF_STREAM + 8, 0x000f0401}, {SELF_STREAM + 8, 0x000e0701},
        {SELF_STREAM + 8, 0x000e0404}, {SELF_STREAM + 12, 17},
        {SELF_STREAM + 16, 0x0003c900}, {OTHER_STREAM + 8, 0x001c0100},
        {OTHER_STREAM + 8, 0x001c0103}, {OTHER_STREAM + 12, 13},
        {OTHER_STREAM + 24, 0x0000c900},
    };
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        unsigned char *field = image + invalid[i].at;
        const uint32_t saved = orre_read_be32(field);
        orre_write_be32(field, invalid[i].value);
        expect(image, FILE_SIZE, 0);
        orre_write_be32(field, saved);
    }
    /* インポート表がストリームより後ろにあっても、それを越えて走査しない。 */
    unsigned char imports[24];
    memcpy(imports, image + IMPORTS, sizeof(imports));
    memmove(image + IMPORTS, image + DOL_STREAM, FILE_SIZE - DOL_STREAM);
    memcpy(image + FILE_SIZE - sizeof(imports), imports, sizeof(imports));
    orre_write_be32(image + 0x24, IMPORTS);
    orre_write_be32(image + 0x28, FILE_SIZE - sizeof(imports));
    for (size_t i = FILE_SIZE - sizeof(imports) + 4; i < FILE_SIZE; i += 8)
        orre_write_be32(image + i, orre_read_be32(image + i) - sizeof(imports));
    expect(image, FILE_SIZE, 1);
    image[FILE_SIZE - sizeof(imports) - 6] = 201;
    expect(image, FILE_SIZE, 0);
    orre_write_be32(image + 0x2c, 0);
    expect(image, FILE_SIZE, 1);
    return 0;
}

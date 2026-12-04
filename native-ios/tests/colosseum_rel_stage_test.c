#include "colosseum_rel_layout.h"
#include "disc_reader.h"
#include "guest_access.h"

#include <assert.h>
#include <string.h>

enum { FILE_SIZE = 0x160 };

static const OrreGc6e01RelSection sections[] = {{0, 0}, {0x6d, 0x28}, {0x94, 0x20}, {0, 0x20}};
const OrreGc6e01RelLayout orre_gc6e01_rel_layouts[] = {
    {7, 0x81c03000, FILE_SIZE, 0x81c03180, 32, sections, 4, {0x81c0306c, 0x81c03070, 0x81c03074},
     {0xfd, 0x08, 0xf1, 0x99, 0x02, 0xd3, 0xce, 0x7c, 0xc1, 0x62,
      0xc8, 0x48, 0xce, 0x31, 0x9c, 0x08, 0xb9, 0x7a, 0xd3, 0x9e}},
    {8, 0x81c24000, FILE_SIZE, 0x81c24180, 32, sections, 4, {0x81c2406c, 0x81c24070, 0x81c24074}, {0}},
    {9, 0x81c06000, FILE_SIZE, 0x81c06180, 32, sections, 4, {0x81c0606c, 0x81c06070, 0x81c06074},
     {0x98, 0xaa, 0xbb, 0x45, 0x34, 0xa3, 0x47, 0xc1, 0x0f, 0x1a,
      0xb6, 0x79, 0x6a, 0xe9, 0xe1, 0x66, 0x91, 0x76, 0x3e, 0x20}},
};
const size_t orre_gc6e01_rel_layout_count = sizeof(orre_gc6e01_rel_layouts) / sizeof(orre_gc6e01_rel_layouts[0]);

static void make_image(unsigned char image[FILE_SIZE], const OrreGc6e01RelLayout *layout) {
    memset(image, 0, FILE_SIZE);
    orre_write_be32(image, layout->id);
    orre_write_be32(image + 0x0c, 4);
    orre_write_be32(image + 0x10, 0x4c);
    orre_write_be32(image + 0x1c, 3);
    orre_write_be32(image + 0x20, 0x20);
    orre_write_be32(image + 0x24, 0xd0);
    orre_write_be32(image + 0x28, 0xb8);
    orre_write_be32(image + 0x2c, 24);
    for (unsigned i = 0; i < 3; ++i) {
        image[0x30 + i] = 1;
        orre_write_be32(image + 0x34 + i * 4, i * 4);
    }
    for (size_t i = 0; i < 4; ++i) {
        orre_write_be32(image + 0x4c + i * 8, sections[i].raw_offset);
        orre_write_be32(image + 0x50 + i * 8, sections[i].size);
    }
    orre_write_be32(image + 0x6c, 0x4bfffffe);
    orre_write_be32(image + 0x70, 0x49fffffd);
    orre_write_be32(image + 0x74, 0x4081fff3);
    orre_write_be32(image + 0xbc, 0xd0);
    orre_write_be32(image + 0xc0, layout->id);
    orre_write_be32(image + 0xc4, 0x120);
    orre_write_be32(image + 0xc8, 8);
    orre_write_be32(image + 0xcc, 0x148);
    const struct { unsigned advance, type, section; uint32_t addend; } records[] = {
        {0, 202, 1, 0}, {0, 2, 0, 0x2300}, {4, 10, 0, 0x80001000},
        {0, 202, 2, 0}, {0, 1, 0, 0x80001040}, {4, 3, 0, 0x80001040}, {2, 4, 0, 0x80001044},
        {2, 5, 0, 0x803f8012}, {2, 6, 0, 0x803f8012}, {0, 203, 0, 0},
        {0, 202, 1, 0}, {8, 11, 1, 0x18}, {0, 202, 3, 0}, {0, 1, 2, 0x1c}, {0, 203, 0, 0},
        {0, 202, 3, 0}, {4, layout->id == 9 ? 11u : 1u, 1, 8}, {0, 203, 0, 0},
    };
    for (size_t i = 0; i < sizeof(records) / sizeof(records[0]); ++i) {
        const unsigned advance = records[i].advance, type = records[i].type, section = records[i].section;
        orre_write_be32(image + 0xd0 + i * 8, advance << 16 | type << 8 | section);
        orre_write_be32(image + 0xd4 + i * 8, records[i].addend);
    }
}

#ifndef ORRE_TEST_REAL_DISC_SHA1
/* 固定済み合成入力だけを通す。実SHA-1版もディスク読取り器と別途リンクして検査する。 */
int orre_disc_bytes_match_sha1(const void *bytes, size_t size, const uint8_t expected[20]) {
    if (size != FILE_SIZE) return 0;
    unsigned char reference[FILE_SIZE];
    for (size_t i = 0; i < orre_gc6e01_rel_layout_count; ++i) {
        const OrreGc6e01RelLayout *layout = orre_gc6e01_rel_layouts + i;
        if (layout->disc_sha1 == expected && layout->id != 8) {
            make_image(reference, layout);
            return memcmp(bytes, reference, size) == 0;
        }
    }
    return 0;
}
#endif

int main(void) {
    const OrreGc6e01RelLayout *layout = orre_gc6e01_rel_layouts;
    const OrreGc6e01RelLayout *linked[] = {orre_gc6e01_rel_layouts + 1};
    const OrreGc6e01DolRange dol[] = {{0x2300, 4}, {0x80001000, 0x80}, {0x803f8000, 0x100}};
    const size_t dol_count = sizeof(dol) / sizeof(dol[0]);
    unsigned char image[FILE_SIZE], before[FILE_SIZE];
    make_image(image, layout);
    memcpy(before, image, FILE_SIZE);
    OrreGc6e01RelStage stage = {0};
    assert(orre_gc6e01_rel_stage_image(image, FILE_SIZE, dol, dol_count, linked, 1, &stage));
    assert(stage.layout == layout);
    assert(stage.image != image);
    const unsigned char *relocated = stage.image;
    assert(memcmp(relocated, before, 0x6c) == 0); /* ヘッダーと節表は未リンク。 */
    assert(memcmp(relocated + 0xb8, before + 0xb8, FILE_SIZE - 0xb8) == 0);
    assert(orre_read_be32(relocated + 0x6c) == UINT32_C(0x48002302));
    assert(orre_read_be32(relocated + 0x70) == UINT32_C(0x4a3fdf91));
    assert(orre_read_be32(relocated + 0x74) == UINT32_C(0x40810013));
    assert(orre_read_be32(relocated + 0x94) == UINT32_C(0x80001040));
    assert(orre_read_be32(relocated + 0x98) == UINT32_C(0x10401044));
    assert(orre_read_be32(relocated + 0x9c) == UINT32_C(0x803f8040));
    assert(orre_read_be32(relocated + FILE_SIZE) == UINT32_C(0x81c030b0));
    assert(orre_read_be32(relocated + FILE_SIZE + 4) == UINT32_C(0x81c24074));
    for (size_t i = 8; i < layout->bss_size; ++i) assert(!relocated[FILE_SIZE + i]);
    assert(memcmp(image, before, FILE_SIZE) == 0);
    assert(!orre_gc6e01_rel_stage_image(image, FILE_SIZE, dol, dol_count, linked, 1, &stage));
    assert(stage.image == relocated);
    orre_gc6e01_rel_release_stage(&stage);
    orre_gc6e01_rel_release_stage(&stage);
    assert(!stage.image && !stage.layout);

    assert(!orre_gc6e01_rel_stage_image(image, FILE_SIZE, dol, dol_count, NULL, 0, &stage));
    assert(!stage.image && !stage.layout);
    assert(memcmp(image, before, FILE_SIZE) == 0);
    assert(!orre_gc6e01_rel_stage_image(image, FILE_SIZE, dol, 1, linked, 1, &stage));
    assert(!orre_gc6e01_rel_stage_image(image, FILE_SIZE, dol, dol_count, NULL, 1, &stage));
    assert(!orre_gc6e01_rel_stage_image(image, FILE_SIZE - 1, dol, dol_count, linked, 1, &stage));
    assert(!orre_gc6e01_rel_stage_image(image, 0x400001, dol, dol_count, linked, 1, &stage));
    image[0x90] ^= 1;
    assert(!orre_gc6e01_rel_stage_image(image, FILE_SIZE, dol, dol_count, linked, 1, &stage));
    assert(!stage.image && !stage.layout);

    const OrreGc6e01RelLayout *far = layout + 2;
    make_image(image, far);
    memcpy(before, image, FILE_SIZE);
    assert(orre_gc6e01_rel_verify_image(image, FILE_SIZE) == far);
    assert(orre_gc6e01_rel_relocations_valid(far, image, FILE_SIZE, dol, dol_count));
    assert(!orre_gc6e01_rel_stage_image(image, FILE_SIZE, dol, dol_count, linked, 1, &stage));
    assert(!stage.image && !stage.layout);
    assert(memcmp(image, before, FILE_SIZE) == 0);
    return 0;
}

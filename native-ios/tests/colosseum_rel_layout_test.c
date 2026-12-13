#include "colosseum_rel_layout.h"
#include "guest_access.h"

#include <assert.h>
#include <string.h>

static void assert_result(const OrreGc6e01RelLayout *layout, const unsigned char *image, size_t size, int expected) {
    unsigned char before[0xa0];
    assert(size <= sizeof(before));
    memcpy(before, image, size);
    assert(orre_gc6e01_rel_image_matches(layout, image, size) == expected);
    assert(memcmp(before, image, size) == 0);
}

int main(void) {
    assert(orre_gc6e01_rel_layout_count == 1);
    const OrreGc6e01RelLayout *layout = orre_gc6e01_rel_layouts;
    unsigned char image[0xa0] = {0};
    orre_write_be32(image, 7);
    orre_write_be32(image + 0x0c, 4);
    orre_write_be32(image + 0x10, 0x4c);
    orre_write_be32(image + 0x1c, 3);
    orre_write_be32(image + 0x20, 0x20);
    orre_write_be32(image + 0x24, 0x98);
    orre_write_be32(image + 0x28, 0x90);
    orre_write_be32(image + 0x2c, 8);
    image[0x30] = 1;
    image[0x31] = 1;
    image[0x32] = 1;
    orre_write_be32(image + 0x34, 12);
    orre_write_be32(image + 0x3c, 4);
    orre_write_be32(image + 0x54, 0x6d);
    orre_write_be32(image + 0x58, 0x10);
    orre_write_be32(image + 0x5c, 0x7c);
    orre_write_be32(image + 0x60, 0x10);
    orre_write_be32(image + 0x68, 0x20);
    assert_result(layout, image, sizeof(image), 1);
#ifdef ORRE_TEST_REL_FINGERPRINT
    assert(orre_gc6e01_rel_verify_image(image, sizeof(image)) == layout);
    assert(!orre_gc6e01_rel_verify_image(image, sizeof(image) - 1));
    assert(!orre_gc6e01_rel_verify_image(NULL, sizeof(image)));
    image[3] = 8; /* 別のモジュールID。 */
    assert(!orre_gc6e01_rel_verify_image(image, sizeof(image)));
    image[3] = 7;
    /* 節表からは区別できない本文と、再配置テーブルの1バイトずつを変更する。 */
    static const size_t changed_bytes[] = {0x70, 0x98};
    for (size_t i = 0; i < sizeof(changed_bytes) / sizeof(changed_bytes[0]); ++i) {
        const size_t offset = changed_bytes[i];
        image[offset] = 1;
        assert_result(layout, image, sizeof(image), 1);
        assert(!orre_gc6e01_rel_verify_image(image, sizeof(image)));
        image[offset] = 0;
        assert(orre_gc6e01_rel_verify_image(image, sizeof(image)) == layout);
    }
#endif
    assert_result(layout, image, sizeof(image) - 1, 0);
    assert(!orre_gc6e01_rel_image_matches(layout, NULL, sizeof(image)));
    assert(orre_gc6e01_rel_executable_address(layout, layout->base + 0x6c));
    assert(orre_gc6e01_rel_executable_address(layout, layout->base + 0x78));
    assert(!orre_gc6e01_rel_executable_address(layout, layout->base - 4));
    assert(!orre_gc6e01_rel_executable_address(layout, layout->base + 0x6e));
    assert(!orre_gc6e01_rel_executable_address(layout, layout->base + 0x7c));
    assert(!orre_gc6e01_rel_executable_address(layout, layout->bss));

    static const struct {
        size_t field;
        uint32_t value;
    } invalid[] = {
        {0, 8}, {0x0c, 256}, {0x10, 0xfffffffc}, {0x14, 0xa1}, {0x1c, 4},
        {0x20, 0}, {0x24, 0xa1}, {0x28, 0x9c}, {0x2c, 7},
        {0x30, 0x02010100}, {0x34, 16}, {0x34, 3}, {0x34, 4}, {0x3c, 0}, {0x54, 0x6c}, {0x60, 0x20},
    };
    for (size_t i = 0; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        unsigned char *field = image + invalid[i].field;
        uint32_t saved = orre_read_be32(field);
        orre_write_be32(field, invalid[i].value);
        assert_result(layout, image, sizeof(image), 0);
        orre_write_be32(field, saved);
    }
    OrreGc6e01RelLayout outside = *layout;
    outside.bss = UINT32_C(0x82000000);
    assert_result(&outside, image, sizeof(image), 0);
    assert(!orre_gc6e01_rel_executable_address(&outside, outside.base + 0x6c));
    assert_result(layout, image, sizeof(image), 1);
    return 0;
}

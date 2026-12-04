#include "colosseum_rel_layout.h"
#include "disc_reader.h"
#include "guest_access.h"

const OrreGc6e01RelLayout *orre_gc6e01_rel_verify_image(const void *image, size_t size) {
    if (!image || size < 4) return NULL;
    const uint32_t id = orre_read_be32(image);
    for (size_t i = 0; i < orre_gc6e01_rel_layout_count; ++i) {
        const OrreGc6e01RelLayout *layout = orre_gc6e01_rel_layouts + i;
        if (layout->id != id) continue;
        return orre_gc6e01_rel_image_matches(layout, image, size) &&
            orre_disc_bytes_match_sha1(image, size, layout->disc_sha1) ? layout : NULL;
    }
    return NULL;
}

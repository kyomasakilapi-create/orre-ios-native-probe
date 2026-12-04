#include "colosseum_rel_internal.h"
#include "guest_access.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    const OrreGc6e01RelLayout *layout;
    unsigned char *image;
    const OrreGc6e01RelLayout *const *linked;
    size_t linked_count;
} Stage;

static uint32_t section_address(const OrreGc6e01RelLayout *layout, size_t section) {
    const uint32_t offset = layout->sections[section].raw_offset & ~1u;
    if (offset) return layout->base + offset;
    uint32_t address = layout->bss;
    for (size_t i = 0; i < section; ++i)
        if (!layout->sections[i].raw_offset) address += layout->sections[i].size;
    return address;
}

static int is_linked(const Stage *stage, const OrreGc6e01RelLayout *layout) {
    if (layout == stage->layout) return 1;
    for (size_t i = 0; i < stage->linked_count; ++i)
        if (stage->linked[i] == layout) return 1;
    return 0;
}

static int write_branch(unsigned char *output, unsigned type, uint32_t target, uint32_t place) {
    const int64_t displacement = type == 2
        ? (target <= INT32_MAX ? (int64_t)target : (int64_t)target - INT64_C(0x100000000))
        : (int64_t)target - place;
    const int64_t reach = type == 11 ? 0x8000 : 0x02000000;
    if (((place | target) & 3u) || displacement < -reach || displacement >= reach) return 0;
    const uint32_t mask = type == 11 ? 0x0000fffcu : 0x03fffffcu;
    orre_write_be32(output, (orre_read_be32(output) & ~mask) | ((uint32_t)displacement & mask));
    return 1;
}

static int apply_patch(void *context, const OrreGc6e01RelPatch *patch) {
    const Stage *stage = context;
    const OrreGc6e01RelLayout *layout = stage->layout;
    uint32_t target = patch->addend;
    if (patch->against) {
        if (!is_linked(stage, patch->against)) return 0;
        target += section_address(patch->against, patch->target_section);
    }
    const uint32_t place = section_address(layout, patch->destination_section) + (uint32_t)patch->offset;
    const int bss = layout->sections[patch->destination_section].raw_offset == 0;
    unsigned char *output = bss ? stage->image + layout->size + (place - layout->bss)
                                : stage->image + (place - layout->base);
    if (patch->width == 2) {
        if (patch->type == 5) target >>= 16;
        if (patch->type == 6) target = (target >> 16) + ((target >> 15) & 1u);
        output[0] = (unsigned char)(target >> 8);
        output[1] = (unsigned char)target;
    } else if (patch->type == 1) {
        orre_write_be32(output, target);
    } else {
        return write_branch(output, patch->type, target, place);
    }
    return 1;
}

int orre_gc6e01_rel_stage_image(const void *image, size_t size, const OrreGc6e01DolRange *dol_ranges,
                              size_t dol_range_count, const OrreGc6e01RelLayout *const *linked,
                              size_t linked_count, OrreGc6e01RelStage *stage) {
    if (!stage || stage->layout || stage->image || (!linked && linked_count) ||
        !image || size < 4 || size > ORRE_GC6E01_REL_REGION_END - ORRE_GC6E01_REL_REGION_START) return 0;
    unsigned char *copy = malloc(size);
    if (!copy) return 0;
    memcpy(copy, image, size);
    const OrreGc6e01RelLayout *layout = orre_gc6e01_rel_verify_image(copy, size);
    if (!layout) {
        free(copy);
        return 0;
    }
    if (layout->bss_size) {
        unsigned char *extended = realloc(copy, size + layout->bss_size);
        if (!extended) {
            free(copy);
            return 0;
        }
        copy = extended;
        memset(copy + size, 0, layout->bss_size);
    }
    Stage work = {layout, copy, linked, linked_count};
    /* 節の書込み先と再配置列は、走査側で重ならないことを検査する。 */
    if (!orre_gc6e01_rel_visit(layout, copy, size, dol_ranges, dol_range_count, apply_patch, &work)) {
        free(copy);
        return 0;
    }
    *stage = (OrreGc6e01RelStage){layout, copy};
    return 1;
}

void orre_gc6e01_rel_release_stage(OrreGc6e01RelStage *stage) {
    if (!stage) return;
    free(stage->image);
    *stage = (OrreGc6e01RelStage){0};
}

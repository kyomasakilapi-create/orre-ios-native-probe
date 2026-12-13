#ifndef ORRE_COLOSSEUM_REL_INTERNAL_H
#define ORRE_COLOSSEUM_REL_INTERNAL_H

#include "colosseum_rel_layout.h"

#define ORRE_GC6E01_REL_REGION_START UINT32_C(0x81c00000)
#define ORRE_GC6E01_REL_REGION_END UINT32_C(0x82000000)

typedef struct {
    const OrreGc6e01RelLayout *against; /* NULLはDOL。 */
    size_t destination_section, offset, width;
    unsigned type, target_section;
    uint32_t addend;
} OrreGc6e01RelPatch;

typedef int (*OrreGc6e01RelVisitor)(void *context, const OrreGc6e01RelPatch *patch);
int orre_gc6e01_rel_visit(const OrreGc6e01RelLayout *layout, const void *image, size_t size,
                         const OrreGc6e01DolRange *dol_ranges, size_t dol_range_count,
                         OrreGc6e01RelVisitor visitor, void *context);

#endif

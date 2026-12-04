#include "colosseum_rel_layout.h"
#include "guest_access.h"

#define REL_REGION_START UINT32_C(0x81c00000)
#define REL_REGION_END UINT32_C(0x82000000)

static int span_inside(size_t start, size_t length, size_t limit) {
    return start <= limit && length <= limit - start;
}

static int executable_offset(const OrreGc6e01RelSection *section, uint32_t offset) {
    return (section->raw_offset & 1u) && !(offset & 3u) && span_inside(offset, 4, section->size);
}

static int valid_slot(const OrreGc6e01RelLayout *layout) {
    return layout && layout->sections && layout->section_count && layout->section_count <= 255 &&
        layout->id > 0 && layout->id <= 255 &&
        layout->base >= REL_REGION_START && !(layout->base & 4095u) &&
        layout->bss >= layout->base && layout->size <= layout->bss - layout->base &&
        layout->bss <= REL_REGION_END && !(layout->bss & 63u) &&
        layout->bss_size <= REL_REGION_END - layout->bss;
}

int orre_gc6e01_rel_executable_address(const OrreGc6e01RelLayout *layout, uint32_t address) {
    if (!valid_slot(layout) || address < layout->base) return 0;
    const uint32_t offset = address - layout->base;
    for (size_t i = 0; i < layout->section_count; ++i) {
        const OrreGc6e01RelSection *section = layout->sections + i;
        const uint32_t start = section->raw_offset & ~1u;
        if (start && !(start & 3u) && span_inside(start, section->size, layout->size) &&
            offset >= start && executable_offset(section, offset - start)) return 1;
    }
    return 0;
}

int orre_gc6e01_rel_image_matches(const OrreGc6e01RelLayout *layout, const void *image, size_t size) {
    if (!valid_slot(layout) || !image || size != layout->size || size < 0x40) return 0;
    const unsigned char *bytes = image;
    const uint32_t version = orre_read_be32(bytes + 0x1c);
    if (version < 1 || version > 3) return 0;
    const size_t header_size = version == 1 ? 0x40 : version == 2 ? 0x48 : 0x4c;
    const size_t table = orre_read_be32(bytes + 0x10);
    const size_t table_size = layout->section_count * 8;
    const size_t name = orre_read_be32(bytes + 0x14);
    const size_t name_size = orre_read_be32(bytes + 0x18);
    const size_t relocations = orre_read_be32(bytes + 0x24);
    const size_t imports = orre_read_be32(bytes + 0x28);
    const size_t import_size = orre_read_be32(bytes + 0x2c);
    if (orre_read_be32(bytes) != layout->id || orre_read_be32(bytes + 0x0c) != layout->section_count ||
        orre_read_be32(bytes + 0x20) != layout->bss_size || table < header_size || (table & 3) ||
        !span_inside(table, table_size, size) || (name && !span_inside(name, name_size, size)) ||
        (relocations && !span_inside(relocations, 0, size)) || (import_size & 7) ||
        (import_size && (imports < header_size || !span_inside(imports, import_size, size)))) return 0;

    uint32_t bss_left = layout->bss_size;
    for (size_t i = 0; i < layout->section_count; ++i) {
        const unsigned char *entry = bytes + table + i * 8;
        const OrreGc6e01RelSection *section = layout->sections + i;
        if (orre_read_be32(entry) != section->raw_offset || orre_read_be32(entry + 4) != section->size)
            return 0;
        const uint32_t start = section->raw_offset & ~1u;
        if (start) {
            if (start < table + table_size || !span_inside(start, section->size, size) ||
                ((section->raw_offset & 1u) && ((start | section->size) & 3u))) return 0;
        } else {
            if (section->raw_offset || section->size > bss_left) return 0;
            bss_left -= section->size;
        }
    }
    for (unsigned i = 0; i < 3; ++i) {
        const unsigned section = bytes[0x30 + i];
        const uint32_t offset = orre_read_be32(bytes + 0x34 + i * 4);
        if (!section || section >= layout->section_count || !executable_offset(layout->sections + section, offset))
            return 0;
        const uint32_t start = layout->sections[section].raw_offset & ~1u;
        if (layout->base + start + offset != layout->entry_addresses[i]) return 0;
    }
    return bss_left == 0;
}

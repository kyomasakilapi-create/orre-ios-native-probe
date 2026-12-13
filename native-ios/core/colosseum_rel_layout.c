#include "colosseum_rel_internal.h"
#include "guest_access.h"

enum { RELOC_RECORD_SIZE = 8, RELOC_NOP = 201, RELOC_SECTION = 202, RELOC_END = 203 };

static int span_inside(size_t start, size_t length, size_t limit) {
    return start <= limit && length <= limit - start;
}

static int executable_offset(const OrreGc6e01RelSection *section, uint32_t offset) {
    return (section->raw_offset & 1u) && !(offset & 3u) && span_inside(offset, 4, section->size);
}

static int valid_slot(const OrreGc6e01RelLayout *layout) {
    return layout && layout->sections && layout->section_count && layout->section_count <= 255 &&
        layout->id > 0 && layout->id <= 255 &&
        layout->base >= ORRE_GC6E01_REL_REGION_START && !(layout->base & 4095u) &&
        layout->bss >= layout->base && layout->size <= layout->bss - layout->base &&
        layout->bss <= ORRE_GC6E01_REL_REGION_END && !(layout->bss & 63u) &&
        layout->bss_size <= ORRE_GC6E01_REL_REGION_END - layout->bss;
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

static const OrreGc6e01RelLayout *import_layout(const OrreGc6e01RelLayout *layout, uint32_t id) {
    if (id == layout->id) return layout;
    for (size_t i = 0; i < orre_gc6e01_rel_layout_count; ++i)
        if (orre_gc6e01_rel_layouts[i].id == id) return orre_gc6e01_rel_layouts + i;
    return NULL;
}

static size_t relocation_width(unsigned type) {
    /* 現行のXD側で扱っているPPC再配置と同じ幅。未知の種類は拒否する。 */
    switch (type) {
    case 1: case 2: case 10: case 11: return 4;
    case 3: case 4: case 5: case 6: return 2;
    default: return 0;
    }
}

static int relocation_target_valid(const OrreGc6e01RelLayout *against, unsigned section, uint32_t addend,
                                   const OrreGc6e01DolRange *dol_ranges, size_t dol_range_count) {
    if (against) {
        if (section >= against->section_count) return 0;
        const OrreGc6e01RelSection *target = against->sections + section;
        /* セクション末尾を示すポインターは合成できる。参照や命令の検証は適用側で行う。 */
        return target->size && addend <= target->size;
    }
    for (size_t i = 0; i < dol_range_count; ++i)
        if (addend >= dol_ranges[i].address && addend - dol_ranges[i].address < dol_ranges[i].size) return 1;
    return 0;
}

static int relocation_stream_valid(const OrreGc6e01RelLayout *layout, const OrreGc6e01RelLayout *against,
                                   const unsigned char *image, size_t start, size_t limit,
                                   const OrreGc6e01DolRange *dol_ranges, size_t dol_range_count,
                                   OrreGc6e01RelVisitor visitor, void *context) {
    const OrreGc6e01RelSection *destination = NULL;
    size_t cursor = 0;
    for (size_t position = start; span_inside(position, RELOC_RECORD_SIZE, limit); position += RELOC_RECORD_SIZE) {
        const unsigned char *record = image + position;
        const unsigned type = record[2], section = record[3];
        if (type == RELOC_END) return 1;
        if (type == RELOC_SECTION) {
            if (section >= layout->section_count || !layout->sections[section].size) return 0;
            destination = layout->sections + section;
            cursor = 0;
            continue;
        }
        const size_t advance = (size_t)record[0] << 8 | record[1];
        if (!destination || !span_inside(cursor, advance, destination->size)) return 0;
        cursor += advance;
        if (type == 0 || type == RELOC_NOP) continue;
        const size_t width = relocation_width(type);
        const uint32_t addend = orre_read_be32(record + 4);
        if (!width || !span_inside(cursor, width, destination->size) ||
            !relocation_target_valid(against, section, addend, dol_ranges, dol_range_count)) return 0;
        const OrreGc6e01RelPatch patch = {against, (size_t)(destination - layout->sections), cursor, width,
                                        type, section, addend};
        if (visitor && !visitor(context, &patch)) return 0;
    }
    return 0;
}

int orre_gc6e01_rel_visit(const OrreGc6e01RelLayout *layout, const void *image, size_t size,
                         const OrreGc6e01DolRange *dol_ranges, size_t dol_range_count,
                         OrreGc6e01RelVisitor visitor, void *context) {
    if ((!dol_ranges && dol_range_count) || !orre_gc6e01_rel_image_matches(layout, image, size)) return 0;
    const unsigned char *bytes = image;
    const size_t import_size = orre_read_be32(bytes + 0x2c);
    if (!import_size) return 1;
    const size_t imports = orre_read_be32(bytes + 0x28), import_end = imports + import_size;
    const size_t relocations = orre_read_be32(bytes + 0x24);
    size_t section_end = orre_read_be32(bytes + 0x10) + layout->section_count * 8;
    const size_t name = orre_read_be32(bytes + 0x14);
    const size_t name_size = orre_read_be32(bytes + 0x18);
    for (size_t i = 0; i < layout->section_count; ++i) {
        const size_t start = layout->sections[i].raw_offset & ~1u;
        const size_t end = start + layout->sections[i].size;
        if (start && end > section_end) section_end = end;
    }
    if (imports < section_end || relocations < section_end || ((imports | relocations) & 3) ||
        import_size / RELOC_RECORD_SIZE > orre_gc6e01_rel_layout_count + 1 ||
        (name && name < import_end && imports < name + name_size)) return 0;

    for (size_t row = imports; row < import_end; row += RELOC_RECORD_SIZE) {
        const uint32_t id = orre_read_be32(bytes + row);
        const size_t start = orre_read_be32(bytes + row + 4);
        const OrreGc6e01RelLayout *against = id ? import_layout(layout, id) : NULL;
        if ((id && !valid_slot(against)) || start < relocations || (start & 3) ||
            (start >= imports && start < import_end) ||
            (name && start >= name && start < name + name_size)) return 0;
        size_t limit = start < imports ? imports : size;
        if (name && start < name && name < limit) limit = name;
        for (size_t other = imports; other < import_end; other += RELOC_RECORD_SIZE) {
            if (other == row) continue;
            const size_t next = orre_read_be32(bytes + other + 4);
            if (id == orre_read_be32(bytes + other) || start == next) return 0;
            if (start < next && next < limit) limit = next;
        }
        if (!relocation_stream_valid(layout, against, bytes, start, limit, dol_ranges, dol_range_count,
                                     visitor, context)) return 0;
    }
    return 1;
}

int orre_gc6e01_rel_relocations_valid(const OrreGc6e01RelLayout *layout, const void *image, size_t size,
                                    const OrreGc6e01DolRange *dol_ranges, size_t dol_range_count) {
    return orre_gc6e01_rel_visit(layout, image, size, dol_ranges, dol_range_count, NULL, NULL);
}

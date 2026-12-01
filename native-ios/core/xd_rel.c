#include "xd_rel.h"
#include <stdlib.h>
#include <string.h>

enum {
    MODULE_LIST = 0x800030c8,
    REL_HEADER_SIZE = 0x40,
    MAX_SECTIONS = 256,
    MAX_MODULES = 256,
    MAX_RELOCATIONS = 0x40000,
    RELOC_NOP = 201,
    RELOC_SECTION = 202,
    RELOC_END = 203
};

typedef struct {
    uint32_t address, size;
    int executable;
} RelSection;

typedef struct {
    unsigned char *output;
    uint32_t value, mask;
} RelPatch;

typedef struct {
    RelPatch *entries;
    size_t size, capacity;
} RelPatches;

static unsigned char *mem(OrreRuntime *runtime, uint32_t address, size_t length) {
    return orre_guest_pointer(runtime->window, address, length);
}

static unsigned char *relative(OrreRuntime *runtime, uint32_t base, uint32_t offset, size_t length) {
    return offset <= UINT32_MAX - base ? mem(runtime, base + offset, length) : NULL;
}

static int listed(OrreRuntime *runtime, uint32_t address, uint32_t id) {
    const unsigned char *list = mem(runtime, MODULE_LIST, 8);
    uint32_t next = orre_read_be32(list);
    for (unsigned n = 0; next && n < MAX_MODULES; ++n) {
        const unsigned char *linked = mem(runtime, next, REL_HEADER_SIZE);
        if (!linked) return -1;
        if (next == address || (id && orre_read_be32(linked) == id)) return 1;
        next = orre_read_be32(linked + 4);
    }
    return next ? -1 : 0;
}

static int prepare_relocations(OrreRuntime *runtime, uint32_t stream, const RelSection *sections,
                               unsigned count, int own, RelPatches *patches) {
    const RelSection *destination = NULL;
    uint32_t offset = 0;
    for (unsigned i = 0; i < MAX_RELOCATIONS; ++i) {
        const unsigned char *entry = relative(runtime, stream, i * 8, 8);
        if (!entry) return 0;
        unsigned type = entry[2], section = entry[3];
        if (type == RELOC_END) return 1;
        if (type == RELOC_SECTION) {
            if (section >= count || !sections[section].size) return 0;
            destination = sections + section;
            offset = 0;
            continue;
        }
        uint32_t advance = (uint32_t)entry[0] << 8 | entry[1];
        if (!destination || advance > destination->size - offset) return 0;
        offset += advance;
        if (type == RELOC_NOP || type == 0) continue;

        unsigned size;
        switch (type) {
        case 1: case 2: case 10: case 11: size = 4; break;
        case 3: case 4: case 5: case 6: size = 2; break;
        default: return 0;
        }
        if (size > destination->size - offset) return 0;
        uint32_t value = orre_read_be32(entry + 4);
        if (own) {
            if (section >= count || !sections[section].address || value > sections[section].size) return 0;
            value += sections[section].address;
        }
        uint32_t address = destination->address + offset;
        unsigned char *output = mem(runtime, address, size);
        if (!output) return 0;
        uint32_t mask = UINT32_MAX;
        if (size == 2) {
            if (type == 5) value >>= 16;
            if (type == 6) value = (value >> 16) + ((value >> 15) & 1u);
            mask = 0xffffu;
        } else if (type != 1) {
            if (type == 10 || type == 11) value -= address;
            mask = type == 11 ? 0xfffcu : 0x03fffffcu;
        }
        if (patches->size == patches->capacity) {
            size_t capacity = patches->capacity ? patches->capacity * 2 : 256;
            RelPatch *entries = realloc(patches->entries, capacity * sizeof *entries);
            if (!entries) return 0;
            patches->entries = entries;
            patches->capacity = capacity;
        }
        patches->entries[patches->size++] = (RelPatch){output, value, mask};
    }
    return 0;
}

static void apply_relocations(const RelPatches *patches) {
    for (size_t i = 0; i < patches->size; ++i) {
        const RelPatch *patch = patches->entries + i;
        unsigned char *output = patch->output;
        if (patch->mask == 0xffffu) {
            output[0] = (unsigned char)(patch->value >> 8);
            output[1] = (unsigned char)patch->value;
        } else {
            uint32_t value = (orre_read_be32(output) & ~patch->mask) | (patch->value & patch->mask);
            orre_write_be32(output, value);
        }
    }
}

int orre_rel_link(OrreRuntime *runtime, void *module, void *bss) {
    if (!orre_runtime_active(runtime)) return 0;
    uint32_t base;
    unsigned char *header = orre_guest_checked(runtime->window, module, REL_HEADER_SIZE, &base);
    if (!header || (base & 3)) return 0;
    uint32_t id = orre_read_be32(header), version = orre_read_be32(header + 0x1c);
    uint32_t count = orre_read_be32(header + 0xc), table_offset = orre_read_be32(header + 0x10);
    uint32_t name = orre_read_be32(header + 0x14), rel_offset = orre_read_be32(header + 0x24);
    uint32_t import_offset = orre_read_be32(header + 0x28), import_size = orre_read_be32(header + 0x2c);
    uint32_t bss_size = orre_read_be32(header + 0x20), bss_address = 0;
    if (!id || !version || version > 3 || !count || count > MAX_SECTIONS || listed(runtime, base, id) ||
        (import_size & 7) || (name && !relative(runtime, base, name, 1)) ||
        (rel_offset && !relative(runtime, base, rel_offset, 0)) ||
        (bss_size && !orre_guest_checked(runtime->window, bss, bss_size, &bss_address))) return 0;
    unsigned char *table = relative(runtime, base, table_offset, count * 8);
    unsigned char *imports = relative(runtime, base, import_offset, import_size);
    if (!table || !imports || table_offset < REL_HEADER_SIZE ||
        (import_size && (import_offset < REL_HEADER_SIZE || import_size > 16))) return 0;

    RelSection sections[MAX_SECTIONS];
    uint32_t used_bss = 0;
    for (unsigned i = 0; i < count; ++i) {
        const unsigned char *entry = table + i * 8;
        uint32_t flags = orre_read_be32(entry), size = orre_read_be32(entry + 4);
        uint32_t offset = flags & ~1u;
        if (offset) {
            if (offset < REL_HEADER_SIZE || !relative(runtime, base, offset, size)) return 0;
            sections[i] = (RelSection){base + offset, size, flags & 1};
        } else {
            if ((flags & 1) || size > bss_size - used_bss) return 0;
            sections[i] = (RelSection){size ? bss_address + used_bss : 0, size, 0};
            used_bss += size;
        }
    }
    for (unsigned i = 0; i < 3; ++i) {
        unsigned section = header[0x30 + i];
        uint32_t offset = orre_read_be32(header + 0x34 + i * 4);
        if (section && (section >= count || !sections[section].executable || (offset & 3) ||
                        offset >= sections[section].size)) return 0;
    }
    unsigned char *list = mem(runtime, MODULE_LIST, 8);
    uint32_t tail = orre_read_be32(list + 4);
    unsigned char *previous = tail ? mem(runtime, tail, REL_HEADER_SIZE) : NULL;
    if (tail && (!previous || orre_read_be32(previous + 4))) return 0;
    unsigned seen = 0;
    uint32_t streams[2];
    RelPatches patches = {0};
    for (uint32_t i = 0; i < import_size; i += 8) {
        uint32_t from = orre_read_be32(imports + i), offset = orre_read_be32(imports + i + 4);
        unsigned kind = from == 0 ? 1 : from == id ? 2 : 0;
        if (!kind || (seen & kind) || offset < REL_HEADER_SIZE || !relative(runtime, base, offset, 8) ||
            !prepare_relocations(runtime, base + offset, sections, count, from != 0, &patches)) {
            free(patches.entries);
            return 0;
        }
        streams[i / 8] = base + offset;
        seen |= kind;
    }

    if (bss_size) memset(mem(runtime, bss_address, bss_size), 0, bss_size);
    apply_relocations(&patches);
    free(patches.entries);
    for (uint32_t i = 0; i < import_size; i += 8) orre_write_be32(imports + i + 4, streams[i / 8]);
    for (unsigned i = 0; i < count; ++i)
        orre_write_be32(table + i * 8, sections[i].address | (uint32_t)sections[i].executable);
    for (unsigned i = 0; i < 3; ++i) {
        unsigned section = header[0x30 + i];
        unsigned char *entry = header + 0x34 + i * 4;
        if (section) orre_write_be32(entry, sections[section].address + orre_read_be32(entry));
    }
    orre_write_be32(header + 0x10, base + table_offset);
    if (name) orre_write_be32(header + 0x14, base + name);
    if (rel_offset) orre_write_be32(header + 0x24, base + rel_offset);
    orre_write_be32(header + 0x28, base + import_offset);
    orre_write_be32(header + 4, 0);
    orre_write_be32(header + 8, tail);
    orre_write_be32(previous ? previous + 4 : list, base);
    orre_write_be32(list + 4, base);
    return 1;
}

int orre_rel_unlink(OrreRuntime *runtime, void *module) {
    if (!orre_runtime_active(runtime)) return 0;
    uint32_t address;
    unsigned char *header = orre_guest_checked(runtime->window, module, REL_HEADER_SIZE, &address);
    if (!header || listed(runtime, address, 0) != 1) return 0;
    unsigned char *list = mem(runtime, MODULE_LIST, 8);
    uint32_t next = orre_read_be32(header + 4), previous = orre_read_be32(header + 8);
    unsigned char *before = previous ? mem(runtime, previous, REL_HEADER_SIZE) : NULL;
    unsigned char *after = next ? mem(runtime, next, REL_HEADER_SIZE) : NULL;
    if ((previous && (!before || orre_read_be32(before + 4) != address)) ||
        (next && (!after || orre_read_be32(after + 8) != address))) return 0;
    orre_write_be32(before ? before + 4 : list, next);
    orre_write_be32(after ? after + 8 : list + 4, previous);
    orre_write_be32(header + 4, 0);
    orre_write_be32(header + 8, 0);
    return 1;
}

int orre_rel_has_code(OrreRuntime *runtime, uint32_t address) {
    if (!orre_runtime_active(runtime) || (address & 3)) return 0;
    uint32_t module = orre_read_be32(mem(runtime, MODULE_LIST, 8));
    for (unsigned m = 0; module && m < MAX_MODULES; ++m) {
        const unsigned char *header = mem(runtime, module, REL_HEADER_SIZE);
        if (!header) return 0;
        uint32_t count = orre_read_be32(header + 0xc);
        if (count > MAX_SECTIONS) return 0;
        const unsigned char *table = mem(runtime, orre_read_be32(header + 0x10), count * 8);
        if (!table) return 0;
        for (unsigned i = 0; i < count; ++i) {
            uint32_t start = orre_read_be32(table + i * 8);
            if (!(start & 1)) continue;
            uint32_t size = orre_read_be32(table + i * 8 + 4);
            start &= ~1u;
            if (size >= 4 && address >= start && address - start <= size - 4) return 1;
        }
        module = orre_read_be32(header + 4);
    }
    return 0;
}

void OSLinkFixed(void *module, void *bss) {
    if (!orre_rel_link(orre_runtime_current(), module, bss)) abort();
}

void OSUnlink(void *module) {
    if (!orre_rel_unlink(orre_runtime_current(), module)) abort();
}

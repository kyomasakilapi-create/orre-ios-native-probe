#include "colosseum_rel_runtime.h"
#include "colosseum_rel_internal.h"
#include "guest_access.h"
#include <string.h>

static const uint8_t resource_fields[] = {0x10, 0x34, 0x38, 0x3c};

static int active(const OrreGc6e01RelRuntime *state) {
    const OrreDispatchState *dispatch = state ? state->dispatch : NULL;
    return dispatch && dispatch->window && dispatch->window->generation == state->generation &&
        dispatch->generation == state->generation && dispatch->linked_context == state;
}

static size_t find_module(const OrreGc6e01RelRuntime *state, uint32_t id) {
    for (size_t i = 0; i < state->count; ++i) {
        if (state->modules[i].layout->id == id) return i;
    }
    return state->count;
}

static const OrreFunctionEntry *linked_entry(const void *context, uint32_t address) {
    const OrreGc6e01RelRuntime *state = context;
    if (!active(state)) return NULL;
    for (size_t i = 0; i < state->count; ++i) {
        if (!(state->loaded & (UINT32_C(1) << i))) continue;
        for (size_t e = 0; e < 3; ++e) {
            const OrreFunctionEntry *entry = &state->modules[i].entries[e];
            if (entry->address == address) return entry;
        }
    }
    return NULL;
}

int orre_gc6e01_rel_runtime_bind(OrreGc6e01RelRuntime *state, OrreDispatchState *dispatch,
                                const OrreGc6e01RelModule *modules, size_t count, const OrreDiscDolMap *dol) {
    if (!state || state->dispatch || !dispatch || !dispatch->window || !modules ||
        !count || count > ORRE_GC6E01_REL_LIMIT || !dol || dol->count > ORRE_DISC_DOL_REGION_LIMIT) return 0;
    for (size_t i = 0; i < count; ++i) {
        const OrreGc6e01RelLayout *layout = modules[i].layout;
        if (!layout || layout->bss < layout->base || layout->size > layout->bss - layout->base ||
            !orre_guest_main(dispatch->window, layout->base, layout->size) ||
            !orre_guest_main(dispatch->window, layout->bss, layout->bss_size)) return 0;
        for (size_t before = 0; before < i; ++before) {
            const OrreGc6e01RelLayout *previous = modules[before].layout;
            if (previous->id == layout->id || (layout->base < previous->bss + previous->bss_size &&
                previous->base < layout->bss + layout->bss_size)) return 0;
        }
        for (size_t j = 0; j < 3; ++j) {
            const OrreFunctionEntry *entry = &modules[i].entries[j];
            if (entry->address != layout->entry_addresses[j] || !entry->native || !entry->name ||
                !entry->floating_parameters || entry->floating_parameters[0] ||
                !entry->word_signature || strcmp(entry->word_signature, "v") ||
                !orre_gc6e01_rel_executable_address(layout, entry->address)) return 0;
        }
    }
    if (!orre_dispatch_bind_linked_entries(dispatch, linked_entry, state)) return 0;
    *state = (OrreGc6e01RelRuntime){.dispatch = dispatch, .generation = dispatch->generation,
                                    .modules = modules, .count = count, .dol = *dol};
    return 1;
}

static void clear_module(OrreGc6e01RelRuntime *state, size_t index) {
    OrreGuestWindow *window = state->dispatch->window;
    const OrreGc6e01RelLayout *layout = state->modules[index].layout;
    state->loaded &= ~(UINT32_C(1) << index);
    state->imports[index] = 0;
    state->resources[index] = (OrreGc6e01RelResource){0};
    memset(orre_guest_main(window, layout->base, layout->size), 0, layout->size);
    if (layout->bss_size) memset(orre_guest_main(window, layout->bss, layout->bss_size), 0, layout->bss_size);
}

static void finalize_header(const OrreGc6e01RelLayout *layout, unsigned char *image) {
    unsigned char *sections = image + orre_read_be32(image + 0x10);
    uint32_t bss = layout->bss;
    for (size_t i = 0; i < layout->section_count; ++i) {
        const OrreGc6e01RelSection *section = &layout->sections[i];
        uint32_t address = 0;
        if (section->raw_offset) address = layout->base + section->raw_offset;
        else if (section->size) {
            address = bss;
            bss += section->size;
        }
        orre_write_be32(sections + i * 8, address);
    }
    const uint32_t imports = orre_read_be32(image + 0x28);
    const uint32_t length = orre_read_be32(image + 0x2c);
    for (uint32_t i = 0; i < length; i += 8) {
        unsigned char *stream = image + imports + i + 4;
        orre_write_be32(stream, layout->base + orre_read_be32(stream));
    }
    static const uint8_t relative_fields[] = {0x10, 0x14, 0x24};
    for (size_t i = 0; i < sizeof relative_fields; ++i) {
        unsigned char *field = image + relative_fields[i];
        const uint32_t offset = orre_read_be32(field);
        if (offset) orre_write_be32(field, layout->base + offset);
    }
    orre_write_be32(image + 0x28, length ? layout->base + imports : 0);
    for (size_t i = 0; i < 3; ++i) orre_write_be32(image + 0x34 + i * 4, layout->entry_addresses[i]);
}

const OrreGc6e01RelLayout *orre_gc6e01_rel_load(OrreGc6e01RelRuntime *state, const void *image, size_t size,
                                             const OrreGc6e01DolRange *dol_ranges, size_t dol_range_count) {
    if (!active(state) || !image || size < 4) return NULL;
    const size_t index = find_module(state, orre_read_be32(image));
    if (index == state->count || (state->loaded & (UINT32_C(1) << index))) return NULL;

    const OrreGc6e01RelLayout *layout = state->modules[index].layout;
    const OrreGc6e01RelLayout *linked[ORRE_GC6E01_REL_LIMIT];
    size_t linked_count = 0;
    for (size_t i = 0; i < state->count; ++i) {
        if ((state->loaded & ~state->closing) & (UINT32_C(1) << i)) linked[linked_count++] = state->modules[i].layout;
    }
    OrreGc6e01RelStage stage = {0};
    if (!orre_gc6e01_rel_stage_image(image, size, dol_ranges, dol_range_count, linked, linked_count, &stage)) return NULL;
    if (stage.layout != layout) {
        orre_gc6e01_rel_release_stage(&stage);
        return NULL;
    }

    /* ステージ済みの未リンクヘッダーから依存先を採取する。 */
    const uint32_t imports = orre_read_be32(stage.image + 0x28);
    const uint32_t length = orre_read_be32(stage.image + 0x2c);
    uint32_t dependencies = 0;
    for (uint32_t i = 0; i < length; i += 8) {
        const uint32_t id = orre_read_be32(stage.image + imports + i);
        if (!id || id == layout->id) continue;
        const size_t dependency = find_module(state, id);
        if (dependency == state->count || !(state->loaded & (UINT32_C(1) << dependency))) {
            orre_gc6e01_rel_release_stage(&stage);
            return NULL;
        }
        dependencies |= UINT32_C(1) << dependency;
    }
    finalize_header(layout, stage.image);
    OrreGuestWindow *window = state->dispatch->window;
    memcpy(orre_guest_main(window, layout->base, layout->size), stage.image, layout->size);
    if (layout->bss_size) {
        memcpy(orre_guest_main(window, layout->bss, layout->bss_size), stage.image + layout->size, layout->bss_size);
    }
    state->imports[index] = dependencies;
    state->loaded |= UINT32_C(1) << index;
    orre_gc6e01_rel_release_stage(&stage);
    return layout;
}

static int can_unload(const OrreGc6e01RelRuntime *state, size_t index) {
    if (index >= state->count || !((state->loaded & ~state->closing) & (UINT32_C(1) << index))) return 0;
    for (size_t i = 0; i < state->count; ++i) {
        if (state->imports[i] & (UINT32_C(1) << index)) return 0;
    }
    return 1;
}

int orre_gc6e01_rel_unload(OrreGc6e01RelRuntime *state, uint32_t id) {
    if (!active(state)) return 0;
    const size_t index = find_module(state, id);
    if (!can_unload(state, index) || state->resources[index].address) return 0;
    clear_module(state, index);
    return 1;
}

static size_t find_resource(const OrreGc6e01RelRuntime *state, uint32_t address) {
    for (size_t i = 0; i < state->count; ++i) {
        if (state->resources[i].address == address) return i;
    }
    return state->count;
}

int orre_gc6e01_rel_link_resource(OrreGc6e01RelRuntime *state, void *resource, size_t size,
                                 uint32_t group, uint32_t handle) {
    if (!active(state) || size < 0x40) return 0;
    OrreGuestWindow *window = state->dispatch->window;
    uint32_t address = 0;
    if (!orre_guest_logical(window, resource, &address) || address < ORRE_MEM1_BASE ||
        address >= ORRE_GC6E01_REL_REGION_START || size > ORRE_GC6E01_REL_REGION_START - address ||
        find_resource(state, address) != state->count) return 0;
    unsigned char *header = orre_guest_main(window, address, size);
    if (!header) return 0;
    const OrreGc6e01RelLayout *layout = orre_gc6e01_rel_load(state, header, size, state->dol.regions, state->dol.count);
    if (!layout) return 0;
    OrreGc6e01RelResource *owner = &state->resources[find_module(state, layout->id)];
    owner->address = address;
    owner->group = group;
    owner->handle = handle;
    const unsigned char *linked = orre_guest_main(window, layout->base, layout->size);
    for (size_t i = 0; i < sizeof resource_fields; ++i) {
        const size_t field = resource_fields[i];
        owner->header[i] = orre_read_be32(header + field);
        orre_write_be32(header + field, orre_read_be32(linked + field));
    }
    return 1;
}

int orre_gc6e01_rel_unlink_resource(OrreGc6e01RelRuntime *state, void *resource, uint32_t group, uint32_t handle) {
    if (!active(state)) return 0;
    uint32_t address = 0;
    unsigned char *header = orre_guest_checked(state->dispatch->window, resource, 0x40, &address);
    if (!header || !address) return 0;
    const size_t index = find_resource(state, address);
    if (!can_unload(state, index) || orre_read_be32(header) != state->modules[index].layout->id) return 0;
    const OrreGc6e01RelResource *owner = &state->resources[index];
    if (owner->group != group || owner->handle != handle) return 0;
    const uint32_t mark = UINT32_C(1) << index;
    state->closing |= mark;
    state->modules[index].entries[1].native();
    for (size_t i = 0; i < sizeof resource_fields; ++i) {
        orre_write_be32(header + resource_fields[i], owner->header[i]);
    }
    state->closing &= ~mark;
    clear_module(state, index);
    return 1;
}

OrreGc6e01RelRuntime *orre_gc6e01_rel_runtime_current(void) {
    const OrreDispatchState *dispatch = orre_dispatch_current();
    if (!dispatch || dispatch->linked_entry != linked_entry) return NULL;
    OrreGc6e01RelRuntime *state = (OrreGc6e01RelRuntime *)dispatch->linked_context;
    return active(state) ? state : NULL;
}

int orre_gc6e01_rel_runtime_unbind(OrreGc6e01RelRuntime *state) {
    if (!active(state) || state->closing || !orre_dispatch_unbind_linked_entries(state->dispatch, state)) return 0;
    for (size_t i = 0; i < state->count; ++i) {
        if (state->loaded & (UINT32_C(1) << i)) clear_module(state, i);
    }
    *state = (OrreGc6e01RelRuntime){0};
    return 1;
}

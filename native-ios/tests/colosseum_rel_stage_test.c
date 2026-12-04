#include "colosseum_rel_runtime.h"
#include "disc_reader.h"
#include "guest_access.h"
#include "runtime_core.h"

#include <assert.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>

enum { FILE_SIZE = 0x160 };

void orre_host_wait_ns(void *context, uint64_t nanoseconds) {
    (void)context;
    (void)nanoseconds;
}

static const OrreGc6e01RelSection sections[] = {{0, 0}, {0x6d, 0x28}, {0x94, 0x20}, {0, 0x20}};
const OrreGc6e01RelLayout orre_gc6e01_rel_layouts[] = {
    {7, 0x81c03000, FILE_SIZE, 0x81c03180, 32, sections, 4, {0x81c0306c, 0x81c03070, 0x81c03074},
     {0xfd, 0x08, 0xf1, 0x99, 0x02, 0xd3, 0xce, 0x7c, 0xc1, 0x62,
      0xc8, 0x48, 0xce, 0x31, 0x9c, 0x08, 0xb9, 0x7a, 0xd3, 0x9e}},
    {8, 0x81c24000, FILE_SIZE, 0x81c24180, 32, sections, 4, {0x81c2406c, 0x81c24070, 0x81c24074},
     {0xc6, 0xf6, 0x18, 0xbb, 0x0b, 0x4f, 0xd5, 0xa4, 0x69, 0x16,
      0x31, 0x4f, 0xd7, 0x73, 0x39, 0xe2, 0x07, 0xf5, 0x9a, 0x30}},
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
    for (unsigned i = 0; i < 3; ++i) {
        image[0x30 + i] = 1;
        orre_write_be32(image + 0x34 + i * 4, i * 4);
    }
    for (size_t i = 0; i < 4; ++i) {
        orre_write_be32(image + 0x4c + i * 8, sections[i].raw_offset);
        orre_write_be32(image + 0x50 + i * 8, sections[i].size);
    }
    if (layout->id == 8) return;
    orre_write_be32(image + 0x24, 0xd0);
    orre_write_be32(image + 0x28, 0xb8);
    orre_write_be32(image + 0x2c, 24);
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
        if (layout->disc_sha1 == expected) {
            make_image(reference, layout);
            return memcmp(bytes, reference, size) == 0;
        }
    }
    return 0;
}
#endif

static const OrreGc6e01DolRange dol[] = {{0x2300, 4}, {0x80001000, 0x80}, {0x803f8000, 0x100}};
static const size_t dol_count = sizeof(dol) / sizeof(dol[0]);
static unsigned entered;
static void entry(void) { ++entered; }

static void expected_abort(int signal_number) {
    _Exit(signal_number == SIGABRT ? 42 : 1);
}

static void check_runtime(int require_unlinked_dependency) {
    OrreGuestWindow window = {0};
    OrreDispatchState dispatch = {0};
    OrreGc6e01RelRuntime runtime = {0};
    assert(orre_guest_window_open(&window));
    const OrreFunctionEntry dol_function = {0x80004000, entry, "DOL", "", "v"};
    assert(orre_dispatch_bind(&dispatch, &window, &dol_function, 1, NULL));
    assert(orre_dispatch_set_current(&dispatch));
    OrreGc6e01RelModule modules[3];
    for (size_t i = 0; i < 3; ++i) {
        modules[i].layout = orre_gc6e01_rel_layouts + i;
        for (size_t j = 0; j < 3; ++j) {
            modules[i].entries[j] = (OrreFunctionEntry){modules[i].layout->entry_addresses[j], entry, "REL", "", "v"};
        }
    }
    const uint32_t address = modules[0].entries[0].address;
    OrreDiscDolMap map = {.count = dol_count};
    memcpy(map.regions, dol, sizeof dol);
    modules[0].entries[0].word_signature = "vi";
    assert(!orre_gc6e01_rel_runtime_bind(&runtime, &dispatch, modules, 3, &map));
    modules[0].entries[0].word_signature = "v";
    assert(orre_gc6e01_rel_runtime_bind(&runtime, &dispatch, modules, 3, &map));
    assert(orre_gc6e01_rel_runtime_current() == &runtime);
    assert(orre_dispatch_lookup_callback(&dispatch, dol_function.address) == entry);
    assert(!orre_dispatch_lookup_callback(&dispatch, address));

    unsigned char root_image[FILE_SIZE], dependency[FILE_SIZE], invalid[FILE_SIZE];
    make_image(root_image, modules[0].layout);
    make_image(dependency, modules[1].layout);
    make_image(invalid, modules[2].layout);
    unsigned char *slot = orre_guest_main(&window, modules[0].layout->base, FILE_SIZE);
    memset(slot, 0xa5, FILE_SIZE);
    assert(!orre_gc6e01_rel_load(&runtime, root_image, FILE_SIZE, dol, dol_count));
    assert(slot[0] == 0xa5 && !orre_dispatch_lookup(&dispatch, address));
    assert(orre_gc6e01_rel_load(&runtime, dependency, FILE_SIZE, dol, dol_count) == modules[1].layout);
    assert(orre_gc6e01_rel_load(&runtime, root_image, FILE_SIZE, dol, dol_count) == modules[0].layout);
    assert(!orre_gc6e01_rel_load(&runtime, root_image, FILE_SIZE, dol, dol_count));
    assert(!orre_gc6e01_rel_load(&runtime, invalid, FILE_SIZE, dol, dol_count));
    assert(!orre_dispatch_lookup_callback(&dispatch, modules[2].entries[0].address));
    assert(orre_read_be32(slot + 0x34) == address && orre_read_be32(root_image + 0x34) == 0);
    assert(orre_read_be32(slot + 0x10) == modules[0].layout->base + 0x4c);
    assert(orre_read_be32(slot + 0x54) == (address | 1u));
    assert(orre_read_be32(slot + 0xbc) == modules[0].layout->base + 0xd0);
    assert(orre_read_be32(slot + 0x94) == 0x80001040);
    const unsigned char *bss = orre_guest_main(&window, modules[0].layout->bss, 32);
    assert(orre_read_be32(bss + 4) == modules[1].entries[2].address);
    assert(orre_dispatch_lookup(&dispatch, address) == entry);
    assert(orre_dispatch_lookup(&dispatch, address + 4) == entry);
    assert(!orre_dispatch_lookup(&dispatch, address + 12));
    assert(!strcmp(orre_dispatch_word_signature(address), "v"));
    orre_dispatch_lookup_callback(&dispatch, address)();
    assert(entered == 1);

    assert(!orre_gc6e01_rel_unload(&runtime, modules[1].layout->id));
    assert(orre_gc6e01_rel_unload(&runtime, modules[0].layout->id));
    assert(!orre_dispatch_lookup_callback(&dispatch, address));
    assert(!orre_read_be32(slot + 0x34) && !orre_read_be32(bss + 4));
    assert(orre_gc6e01_rel_load(&runtime, root_image, FILE_SIZE, dol, dol_count) == modules[0].layout);
    assert(orre_gc6e01_rel_runtime_unbind(&runtime));
    assert(!orre_dispatch_lookup_callback(&dispatch, modules[1].entries[0].address));
    assert(orre_dispatch_lookup_callback(&dispatch, dol_function.address) == entry);

    assert(orre_gc6e01_rel_runtime_bind(&runtime, &dispatch, modules, 3, &map));
    unsigned char *resource = orre_guest_main(&window, 0x80600000, FILE_SIZE);
    unsigned char *other = orre_guest_main(&window, 0x80601000, FILE_SIZE);
    memcpy(resource, root_image, FILE_SIZE);
    memcpy(other, dependency, FILE_SIZE);
    assert(!orre_gc6e01_rel_link_resource(&runtime, resource, FILE_SIZE, 1, 7));
    assert(memcmp(resource, root_image, FILE_SIZE) == 0);
    if (require_unlinked_dependency) {
        assert(signal(SIGABRT, expected_abort) != SIG_ERR);
        orre_gc6e01_rel_require_resource(resource, FILE_SIZE, 1, 7);
        _Exit(1);
    }
    orre_gc6e01_rel_require_resource(other, FILE_SIZE, 2, 8);
    orre_gc6e01_rel_require_resource((void *)(uintptr_t)0x80600000, FILE_SIZE, 1, 7);
    assert(!orre_gc6e01_rel_link_resource(&runtime, resource, FILE_SIZE, 1, 7));
    assert(orre_read_be32(resource + 0x34) == address);
    assert(orre_read_be32(resource + 0x10) == modules[0].layout->base + 0x4c);
    assert(!orre_gc6e01_rel_release_resource(other, 2, 8));
    assert(!orre_gc6e01_rel_unload(&runtime, modules[0].layout->id));
    assert(!orre_gc6e01_rel_release_resource(resource, 2, 7));
    assert(!orre_gc6e01_rel_release_resource(resource, 1, 8));
    assert(entered == 1);
    assert(orre_gc6e01_rel_release_resource(resource, 1, 7));
    assert(entered == 2 && memcmp(resource, root_image, FILE_SIZE) == 0);
    assert(!orre_dispatch_lookup_callback(&dispatch, address));
    assert(orre_gc6e01_rel_link_resource(&runtime, resource, FILE_SIZE, 1, 7));
    assert(orre_gc6e01_rel_release_resource(resource, 1, 7));
    assert(orre_gc6e01_rel_release_resource(other, 2, 8));
    assert(entered == 4 && memcmp(other, dependency, FILE_SIZE) == 0);
    assert(orre_gc6e01_rel_runtime_unbind(&runtime));
    assert(!orre_gc6e01_rel_runtime_current());
    assert(orre_dispatch_set_current(NULL));
    orre_guest_window_close(&window);
}

int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1], "require-unlinked-dependency")) {
        check_runtime(1);
        return 1;
    }
    const OrreGc6e01RelLayout *layout = orre_gc6e01_rel_layouts;
    const OrreGc6e01RelLayout *linked[] = {orre_gc6e01_rel_layouts + 1};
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
    check_runtime(0);
    return 0;
}

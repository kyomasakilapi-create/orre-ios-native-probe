#include "runtime_core.h"
#include "function_dispatch.h"
#include <stdlib.h>
#include <string.h>

enum { CLASS_FLAGS=4, CLASS_LIBRARY=8, CLASS_PARENT=0x14, CLASS_NEXT=0x18, CLASS_CHILD=0x1c,
       CLASS_AMNESIA=0x38, CLASS_SIZE=0x3c };
static const uint32_t root_class = UINT32_C(0x80418b50); // 固定版の hsdClass

int32_t hsdIsDescendantOf(void *info, void *parent);

static OrreGuestWindow *window(void) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime) abort();
    return runtime->window;
}

static unsigned char *class_at(OrreGuestWindow *guest, uint32_t address) {
    unsigned char *info = orre_guest_pointer(guest, address, CLASS_SIZE);
    if (!info) abort();
    return info;
}

int32_t hsdObjIsDescendantOf(const void *object, void *parent) {
    if (!object || !parent) return 0;
    OrreGuestWindow *guest = window();
    const unsigned char *bytes = orre_guest_checked(guest, object, 4, NULL);
    if (!bytes) abort();
    uint32_t info = orre_read_be32(bytes);
    return info ? hsdIsDescendantOf(class_at(guest, info), parent) : 0;
}

static int same_library(OrreGuestWindow *guest, const unsigned char *info, const char *name) {
    uint32_t address = orre_read_be32(info + CLASS_LIBRARY);
    char library[256];
    if (!address || !orre_guest_string(guest, (void *)(uintptr_t)address, library, sizeof library)) abort();
    return !strcmp(library, name);
}

static void release_tree(OrreGuestWindow *guest, unsigned char *info, unsigned depth, unsigned *remaining) {
    if (!depth || !*remaining) abort();
    --*remaining;
    uint32_t child = orre_read_be32(info + CLASS_CHILD);
    while (child) {
        unsigned char *node = class_at(guest, child);
        child = orre_read_be32(node + CLASS_NEXT);
        orre_write_be32(node + CLASS_NEXT, 0);
        release_tree(guest, node, depth - 1, remaining);
    }
    uint32_t callback = orre_read_be32(info + CLASS_AMNESIA);
    if (callback) ((void (*)(void *))colo_fn_host(callback))(info);
    orre_write_be32(info + CLASS_CHILD, 0);
    orre_write_be32(info + CLASS_PARENT, 0);
    orre_write_be32(info + CLASS_FLAGS, orre_read_be32(info + CLASS_FLAGS) & ~UINT32_C(1));
}

void hsdForgetClassLibrary(const void *name) {
    OrreGuestWindow *guest = window();
    unsigned char *root = class_at(guest, root_class);
    if (!(orre_read_be32(root + CLASS_FLAGS) & 1)) return;
    char supplied[256];
    if (name && !orre_guest_string(guest, name, supplied, sizeof supplied)) abort();
    const char *library = name ? supplied : "sysdolphin_base_library";
    unsigned remaining = 4096;
    if (same_library(guest, root, library)) {
        release_tree(guest, root, 128, &remaining);
        return;
    }
    unsigned char *link = root + CLASS_CHILD;
    while (orre_read_be32(link)) {
        if (!remaining) abort();
        --remaining;
        unsigned char *node = class_at(guest, orre_read_be32(link));
        uint32_t next = orre_read_be32(node + CLASS_NEXT);
        if (same_library(guest, node, library)) {
            release_tree(guest, node, 128, &remaining);
            orre_write_be32(node + CLASS_NEXT, 0);
            orre_write_be32(link, next);
        } else {
            link = node + CLASS_NEXT;
        }
    }
}

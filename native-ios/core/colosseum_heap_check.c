#include "runtime_core.h"
#include <limits.h>

/* GC6E01's heap descriptor and cell headers hold guest words in big-endian
 * order. The heap is owned by the existing GC6E01 allocator. */
#define GC6_HEAP_GLOBALS UINT32_C(0x8047a6e8)
enum { HEAP_DESCRIPTOR_SIZE = 12, HEAP_HEADER_SIZE = 32, HEAP_MIN_CELL_SIZE = 64 };

static int inspect_cells(OrreGuestWindow *window, uint32_t first, uint32_t start, uint32_t end,
                         uint32_t *remaining, uint32_t *free_payload) {
    uint32_t previous = 0;
    for (uint32_t address = first; address;) {
        if ((address % HEAP_HEADER_SIZE) || address < start || address >= end ||
            end - address < HEAP_MIN_CELL_SIZE) return 0;
        const unsigned char *cell = orre_guest_mem1(window, address, HEAP_HEADER_SIZE);
        if (!cell || orre_read_be32(cell) != previous) return 0;

        const uint32_t next = orre_read_be32(cell + 4), size = orre_read_be32(cell + 8);
        if (size < HEAP_MIN_CELL_SIZE || (size % HEAP_HEADER_SIZE) ||
            size > end - address || size > *remaining) return 0;
        *remaining -= size;
        if (free_payload) {
            // The allocator maintains a sorted, coalesced free list.
            if (next && address + size >= next) return 0;
            *free_payload += size - HEAP_HEADER_SIZE;
        }
        previous = address;
        address = next;
    }
    return 1;
}

int32_t OSCheckHeap(int32_t heap) {
    OrreRuntime *runtime = orre_runtime_current();
    if (heap < 0 || !runtime) return -1;
    OrreGuestWindow *window = runtime->window;
    const unsigned char *globals = orre_guest_mem1(window, GC6_HEAP_GLOBALS, 16);
    if (!globals) return -1;
    const uint32_t array = orre_read_be32(globals), count = orre_read_be32(globals + 4);
    const uint32_t start = orre_read_be32(globals + 8), end = orre_read_be32(globals + 12);
    uint64_t descriptor_address = (uint64_t)array + (uint64_t)heap * HEAP_DESCRIPTOR_SIZE;
    if (!array || count > INT32_MAX || (uint32_t)heap >= count || descriptor_address > UINT32_MAX ||
        (array % 4) || end < start) return -1;
    const unsigned char *descriptor = orre_guest_mem1(window, (uint32_t)descriptor_address, HEAP_DESCRIPTOR_SIZE);
    if (!descriptor) return -1;

    uint32_t remaining = orre_read_be32(descriptor), free_payload = 0;
    if (remaining > INT32_MAX ||
        !inspect_cells(window, orre_read_be32(descriptor + 8), start, end, &remaining, NULL) ||
        !inspect_cells(window, orre_read_be32(descriptor + 4), start, end, &remaining, &free_payload) ||
        remaining) return -1;
    return (int32_t)free_payload;
}

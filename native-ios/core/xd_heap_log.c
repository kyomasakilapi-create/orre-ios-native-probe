#include "runtime_core.h"

void colo_log(const char *format, ...);

void colo_xd_alloc_failed(int32_t heap, uint32_t bytes) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime) {
        colo_log("GSmem: %u バイトの確保に失敗（ヒープ %d、実行環境未登録）\n", bytes, heap);
        return;
    }
    const uint32_t serial = ++runtime->heap_log_failures;
    if (serial > 16 && serial % 256) return;

    // 固定USA版のHeapArrayとNumHeaps。移植版が使う32MiBの範囲内で調べる。
    const unsigned char *table = orre_guest_main(runtime->window, UINT32_C(0x804eaa80), 8);
    const uint32_t base = orre_read_be32(table);
    const uint32_t count = orre_read_be32(table + 4);
    if (heap < 0 || count > 16 || (uint32_t)heap >= count ||
        !orre_guest_main(runtime->window, base, count * 0x30)) {
        colo_log("GSmem: %u バイトの確保に失敗（ヒープ %d、記述子未確認）\n", bytes, heap);
        return;
    }

    const unsigned char *descriptor = orre_guest_main(runtime->window, base + (uint32_t)heap * 0x30, 0x30);
    const uint32_t capacity = orre_read_be32(descriptor);
    if (capacity > ORRE_MAIN_SIZE) {
        colo_log("GSmem: %u バイトの確保に失敗（ヒープ %d、容量が範囲外）\n", bytes, heap);
        return;
    }
    uint32_t largest = 0, free_bytes = 0, blocks = 0;
    uint32_t address = orre_read_be32(descriptor + 4);
    while (address && blocks < 100000) {
        const unsigned char *cell = orre_guest_main(runtime->window, address, 12);
        if (!cell) break;
        const uint32_t size = orre_read_be32(cell + 8);
        if (size < 12 || size > capacity - free_bytes) break;
        free_bytes += size;
        if (size > largest) largest = size;
        ++blocks;
        address = orre_read_be32(cell + 4);
    }
    colo_log("GSmem: %u バイトの確保に失敗（ヒープ %d、空き %u/%u バイト、%u ブロック、最大 %u バイト%s）\n",
             bytes, heap, free_bytes, capacity, blocks, largest, address ? "、空きリストの途中まで" : "");
}

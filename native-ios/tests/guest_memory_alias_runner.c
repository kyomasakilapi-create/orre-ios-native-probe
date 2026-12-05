#include "guest_access.h"
#include <stdio.h>

int main(void) {
    OrreGuestWindow memory = {0};
    int ok = 0;
#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "MEM1共有マッピングの検査失敗（行%d） %s\n", __LINE__, orre_guest_window_error()); \
        goto done; \
    } \
} while (0)
    for (unsigned session = 0; session < 2; ++session) {
        CHECK(orre_guest_window_open(&memory));
        CHECK(orre_guest_base && !(orre_guest_base & UINT32_MAX));
        CHECK((uintptr_t)memory.mem1 == orre_guest_base + ORRE_MEM1_BASE);
        CHECK((uintptr_t)memory.mem1_uncached == orre_guest_base + ORRE_MEM1_UNCACHED_BASE);

        const uint32_t offsets[] = {0, 0x4000, ORRE_MEM1_SIZE, ORRE_MAIN_SIZE - 1};
        for (size_t i = 0; i < sizeof(offsets) / sizeof(offsets[0]); ++i) {
            uint32_t offset = offsets[i];
            uint32_t address = ORRE_MEM1_UNCACHED_BASE + offset;
            uint32_t logical = 0;
            volatile unsigned char *cached = orre_guest_pointer(&memory, ORRE_MEM1_BASE + offset, 1);
            volatile unsigned char *uncached = orre_guest_pointer(&memory, address, 1);
            CHECK(cached == memory.mem1 + offset && uncached == memory.mem1_uncached + offset);
            CHECK(orre_guest_checked(&memory, (const void *)uncached, 1, &logical) == (const void *)uncached);
            CHECK(logical == address && *cached == 0 && *uncached == 0);
            *cached = 0x12;
            CHECK(*uncached == 0x12);
            *uncached = 0xab;
            CHECK(*cached == 0xab);
        }

        /* 変換済みコードのアドレス計算と同じ経路を、ヘルパーを挟まずに通る。 */
        volatile unsigned char *raw = (void *)(uintptr_t)(orre_guest_base + ORRE_MEM1_BASE + 0x4110);
        const uintptr_t alias_delta = ORRE_MEM1_UNCACHED_BASE - ORRE_MEM1_BASE;
        volatile unsigned char *raw_alias = (void *)((uintptr_t)raw + alias_delta);
        raw[0] = 0xcd;
        raw_alias[1] = 0xef;
        CHECK(raw_alias[0] == 0xcd && raw[1] == 0xef);

        CHECK(!orre_guest_mem1(&memory, ORRE_MEM1_UNCACHED_BASE, 1));
        CHECK(!orre_guest_mem1(&memory, ORRE_MEM1_BASE + ORRE_MEM1_SIZE, 1));
        CHECK(!orre_guest_pointer(&memory, ORRE_MEM1_BASE + ORRE_MAIN_SIZE - 1, 2));
        CHECK(!orre_guest_pointer(&memory, ORRE_MEM1_UNCACHED_BASE + ORRE_MAIN_SIZE - 1, 2));
        CHECK(!orre_guest_pointer(&memory, ORRE_MEM1_UNCACHED_BASE + ORRE_MAIN_SIZE, 1));
        CHECK(!orre_guest_pointer(&memory, ORRE_MEM1_UNCACHED_BASE - 1, 1));
        CHECK(!orre_guest_pointer(&memory, ORRE_MEM1_UNCACHED_BASE, SIZE_MAX));
        CHECK(orre_guest_enable_locked_cache(&memory));
        unsigned char *locked = orre_guest_pointer(&memory, ORRE_LOCKED_CACHE_BASE, 1);
        CHECK(locked && *locked == 0);
        *locked = 0x34;
        CHECK(memory.mem1[0] == 0xab);

        orre_guest_window_close(&memory);
        CHECK(!orre_guest_base && !memory.mem1 && !memory.mem1_uncached);
    }
    puts("MEM1の両ビューへの書き込み、範囲検査、別領域の分離、2回の確保・解放に成功しました。");
    ok = 1;
done:
    orre_guest_window_close(&memory);
    return ok ? 0 : 1;
#undef CHECK
}

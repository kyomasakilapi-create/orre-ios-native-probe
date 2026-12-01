/* Self-authored fixture of the selected, MIT-licensed native runtime APIs. */
#include "runtime_check.h"
#include "runtime_core.h"
#include <stdio.h>

static uint64_t fixture_clock(void *context) { return *(uint64_t *)context; }
static void fixture_event(void *context, int32_t result, uint32_t token) { *(uint32_t *)context += (uint32_t)result + token; }
int orre_assetfree_runtime_selftest(char *message, size_t capacity) {
    OrreGuestWindow window = {0};
    OrreRuntime runtime = {0};
    uint64_t clock = 1000000000;
    uint32_t counter = 0;
    int checks = 0, bound = 0;
    const char *failure = NULL;
    if (!message || !capacity) return 0;
#define CHECK(test, reason) do { if (!(test)) { failure = reason; goto done; } ++checks; } while (0)
    CHECK(orre_guest_window_open(&window), "データ領域を確保できませんでした。");
    OrreDiscBoot boot = {.entry=0, .arena_low=0x80004000u, .arena_high=0x81800000u, .loaded_bytes=0};
    CHECK(orre_runtime_bind(&runtime, &window, &boot, fixture_clock, &clock), "自作runtimeのbindに失敗しました。");
    bound = 1;
    OSInit();
    CHECK(runtime.initialized == 1, "初期化フラグが一致しません。");
    CHECK(OSGetPhysicalMemSize() == ORRE_MEM1_SIZE, "MEM1のサイズが一致しません。");
    unsigned char *allocation = OSAllocFromArenaLo(64, 32);
    CHECK(allocation != NULL, "arenaの確保に失敗しました。");
    orre_write_be32(allocation, 0x12345678u);
    CHECK(allocation[0] == 0x12 && allocation[3] == 0x78 && orre_read_be32(allocation) == 0x12345678u, "BEデータの往復が不一致です。");
    CHECK(orre_guest_pointer(&window, ORRE_MEM1_BASE - 1, 2) == NULL, "境界外の参照を拒否できません。");
    CHECK(orre_runtime_enqueue(&runtime, fixture_event, &counter, 7, 3), "イベントの登録に失敗しました。");
    CHECK(orre_runtime_poll(&runtime) == 1 && counter == 10, "静的callbackの実行が不一致です。");
    uint64_t before = orre_runtime_ticks(&runtime);
    clock += 1000000000;
    CHECK(orre_runtime_ticks(&runtime) - before == 40500000, "時計の変換が不一致です。");
done:
    if (bound) { orre_runtime_clear_events(&runtime); if (!orre_runtime_unbind(&runtime)) failure = "runtimeを解放できませんでした。"; }
    orre_guest_window_close(&window);
    if (failure) snprintf(message, capacity, "FAIL: %s 成功済 %d項目 / %s", failure, checks, orre_guest_window_error());
    else snprintf(message, capacity, "PASS: 自作runtime %d項目。静的callback・BE・境界・時計", checks);
#undef CHECK
    return failure == NULL && checks == 10;
}
#ifdef ORRE_FIXTURE_MAIN
int main(void) { char message[1024]; int passed = orre_assetfree_runtime_selftest(message, sizeof(message)); puts(message); return passed ? 0 : 1; }
#endif

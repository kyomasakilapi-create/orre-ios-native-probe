#include "game_subset.h"
#include "guest_window.h"
#include "disc_header.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

/* 公開ソースを変換した関数。64bitホストへGameCubeのlong型定義を持ち込まない。 */
extern int32_t HSD_Rand(void);
extern float HSD_Randf(void);
extern int32_t HSD_Randi(int32_t);
extern uint16_t GSrand(void);
extern void fn_800E0C78(void);
extern void _HSD_RandForgetMemory(void);
extern uint32_t orre_bridge_rand_address(void);
extern uint32_t orre_bridge_call_rand(uint32_t);

#define SEED UINT32_C(0x80478C90)
#define SEED_PTR UINT32_C(0x80478C94)
#define OTHER_SEED UINT32_C(0x80001000)
#define GSRAND_ADDRESS UINT32_C(0x800E0C54)
static int released;
static void *last_checked;

/* 限定試験のためのホストサービス。ゲーム用OSの実装が完成したという意味ではない。 */
uint64_t orre_subset_OSGetTime(void) { return UINT64_C(0x1234567889ABCDEF); }
int fn_801A6990(void *pointer) { last_checked = pointer; return released; }

typedef void (*NativeFunction)(void);
typedef struct { uint32_t address; NativeFunction function; } FunctionEntry;
static const FunctionEntry functions[] = {
    {GSRAND_ADDRESS, (NativeFunction)GSrand},
    {UINT32_C(0x801ADCD8), (NativeFunction)HSD_Rand}
};

static NativeFunction lookup(uint32_t address) {
    size_t low = 0, high = sizeof(functions) / sizeof(functions[0]);
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        if (functions[middle].address == address) return functions[middle].function;
        if (functions[middle].address < address) low = middle + 1;
        else high = middle;
    }
    return NULL;
}

void *orre_subset_fn(void *guest_pointer) {
    uint32_t address = (uint32_t)(uintptr_t)guest_pointer;
    NativeFunction function = lookup(address);
    if (!function) {
        /* 未登録のコードアドレスをゲストRAMとして実行しない。 */
        fprintf(stderr, "未登録の関数アドレス: %08x\n", address);
        abort();
    }
    return (void *)function;
}

static void write32(OrreGuestWindow *window, uint32_t address, uint32_t value) {
    unsigned char *p = orre_guest_mem1(window, address, 4);
    if (!p) abort();
    p[0] = (unsigned char)(value >> 24); p[1] = (unsigned char)(value >> 16);
    p[2] = (unsigned char)(value >> 8); p[3] = (unsigned char)value;
}
static uint32_t read32(OrreGuestWindow *window, uint32_t address) {
    unsigned char *p = orre_guest_mem1(window, address, 4);
    if (!p) abort();
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

int orre_game_subset_self_test(char *message, size_t capacity) {
    OrreGuestWindow window;
    if (!orre_guest_window_open(&window)) {
        snprintf(message, capacity, "原作関数のデータ領域を確保できません。\n%s", orre_guest_window_error());
        return 0;
    }
    int passed = 0;
#define CHECK(condition) do { if (!(condition)) { snprintf(message, capacity, "原作関数の限定検証に失敗しました（行%d）。", __LINE__); goto done; } ++passed; } while (0)
    write32(&window, SEED, 1);
    write32(&window, SEED_PTR, SEED);
    /* 既知の系列値。実装した式をもう一度使って期待値を計算しない。 */
    const uint32_t states[] = {2745024u, 3357800067u, 415139642u, 3884216597u, 3403800452u, 1030492215u};
    const uint32_t values[] = {41u, 51235u, 6334u, 59268u, 51937u, 15724u};
    for (size_t i = 0; i < 6; ++i) {
        CHECK((uint32_t)HSD_Rand() == values[i]);
        CHECK(read32(&window, SEED) == states[i]);
    }
    write32(&window, SEED, 1);
    CHECK(GSrand() == 41);
    write32(&window, SEED, 1);
    CHECK(HSD_Randf() == 41.0f / 65536.0f);
    write32(&window, SEED, 1);
    CHECK(HSD_Randi(100000) == 62);
    fn_800E0C78();
    CHECK(read32(&window, SEED) == UINT32_C(0x89ABCDEF));
    write32(&window, OTHER_SEED, 1);
    write32(&window, SEED_PTR, OTHER_SEED);
    released = 0; last_checked = NULL;
    _HSD_RandForgetMemory();
    CHECK(last_checked == orre_guest_mem1(&window, OTHER_SEED, 4));
    CHECK(read32(&window, SEED_PTR) == OTHER_SEED);
    released = 1;
    _HSD_RandForgetMemory();
    CHECK(read32(&window, SEED_PTR) == SEED);
    CHECK(orre_bridge_rand_address() == GSRAND_ADDRESS);
    write32(&window, SEED, 1);
    CHECK(orre_bridge_call_rand(GSRAND_ADDRESS) == 41);
    CHECK(lookup(0) == NULL && lookup(UINT32_C(0x80000004)) == NULL);
    snprintf(message, capacity, "原作の限定関数・データ参照・間接呼出し：%d項目成功。ゲーム全体の実行は未実装です。", passed);
done:
    orre_guest_window_close(&window);
    return passed == 22;
#undef CHECK
}

int orre_native_full_self_test(char *message, size_t capacity) {
    char basic[1024], game[1024], disc[1024];
    if (!orre_native_self_test(basic, sizeof(basic))) { snprintf(message, capacity, "%s", basic); return 0; }
    if (!orre_game_subset_self_test(game, sizeof(game))) { snprintf(message, capacity, "%s\n%s", basic, game); return 0; }
    int success = orre_disc_header_self_test(disc, sizeof(disc));
    snprintf(message, capacity, "%s\n%s\n%s", basic, game, disc);
    return success;
}

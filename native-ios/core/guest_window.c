#include "guest_window.h"
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <sys/mman.h>
#endif

uint64_t orre_guest_base;
#define WINDOW_SIZE (UINT64_C(1) << 32)

int orre_guest_window_open(OrreGuestWindow *window) {
    if (!window || orre_guest_base) return 0;
    memset(window, 0, sizeof(*window));
#ifdef _WIN32
    /* Windows上の実行試験専用。候補アドレスを一度取得し、空きのままなら再予約する。 */
    for (int attempt = 0; attempt < 8; ++attempt) {
        void *candidate = VirtualAlloc(NULL, (SIZE_T)(2 * WINDOW_SIZE), MEM_RESERVE, PAGE_NOACCESS);
        if (!candidate) return 0;
        uintptr_t aligned = ((uintptr_t)candidate + WINDOW_SIZE - 1) & ~(uintptr_t)(WINDOW_SIZE - 1);
        VirtualFree(candidate, 0, MEM_RELEASE);
        window->reservation = VirtualAlloc((void *)aligned, (SIZE_T)WINDOW_SIZE, MEM_RESERVE, PAGE_NOACCESS);
        if (window->reservation) break;
    }
    if (!window->reservation) return 0;
    window->reservation_size = (size_t)WINDOW_SIZE;
    window->mem1 = VirtualAlloc((unsigned char *)window->reservation + ORRE_MEM1_BASE,
                               ORRE_MEM1_SIZE, MEM_COMMIT, PAGE_READWRITE);
#else
    /* 実行権限は付与しない。仮想領域だけを予約し、MEM1の24MiBのみ読み書き可能にする。 */
    size_t reserve = (size_t)(2 * WINDOW_SIZE);
    void *candidate = mmap(NULL, reserve, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (candidate == MAP_FAILED) return 0;
    uintptr_t start = (uintptr_t)candidate;
    uintptr_t aligned = (start + WINDOW_SIZE - 1) & ~(uintptr_t)(WINDOW_SIZE - 1);
    size_t before = (size_t)(aligned - start);
    size_t after = reserve - before - (size_t)WINDOW_SIZE;
    if (before) munmap(candidate, before);
    if (after) munmap((void *)(aligned + WINDOW_SIZE), after);
    window->reservation = (void *)aligned;
    window->reservation_size = (size_t)WINDOW_SIZE;
    unsigned char *mem1 = (unsigned char *)window->reservation + ORRE_MEM1_BASE;
    if (mprotect(mem1, ORRE_MEM1_SIZE, PROT_READ | PROT_WRITE) == 0) window->mem1 = mem1;
#endif
    if (!window->mem1) {
        orre_guest_window_close(window);
        return 0;
    }
    orre_guest_base = (uint64_t)(uintptr_t)window->reservation;
    return 1;
}

void orre_guest_window_close(OrreGuestWindow *window) {
    if (!window || !window->reservation) return;
    if (orre_guest_base == (uint64_t)(uintptr_t)window->reservation) orre_guest_base = 0;
#ifdef _WIN32
    VirtualFree(window->reservation, 0, MEM_RELEASE);
#else
    munmap(window->reservation, window->reservation_size);
#endif
    memset(window, 0, sizeof(*window));
}

void *orre_guest_mem1(OrreGuestWindow *window, uint32_t address, size_t length) {
    if (!window || !window->mem1 || address < ORRE_MEM1_BASE) return NULL;
    uint32_t offset = address - ORRE_MEM1_BASE;
    if (offset > ORRE_MEM1_SIZE || length > ORRE_MEM1_SIZE - offset) return NULL;
    return window->mem1 + offset;
}

extern uint32_t orre_probe_add(uint32_t *, uint32_t);
extern uint32_t orre_probe_guest_address(void *);
extern uint32_t *orre_probe_next(uint32_t *);
extern float orre_probe_float_sum(const float *);
extern uint32_t orre_probe_null(void *);
extern uint32_t orre_probe_fixed_read(void);

int orre_native_self_test(char *message, size_t capacity) {
    OrreGuestWindow window;
    if (!orre_guest_window_open(&window)) {
        snprintf(message, capacity, "4GiB境界のデータ領域を確保できませんでした。実機のアドレス空間の確認が必要です。");
        return 0;
    }
    unsigned char *value = orre_guest_mem1(&window, ORRE_MEM1_BASE, 4);
    const unsigned char initial[] = {0x01, 0x02, 0x03, 0x04};
    memcpy(value, initial, sizeof(initial));
    uint32_t *guest = (uint32_t *)(uintptr_t)ORRE_MEM1_BASE;
    int passed = 0;
#define CHECK(condition) do { if (!(condition)) { snprintf(message, capacity, "静的変換の検証に失敗しました（行%d）。", __LINE__); goto done; } ++passed; } while (0)
    CHECK(orre_probe_add(guest, 3) == UINT32_C(0x01020307));
    CHECK(value[0] == 1 && value[1] == 2 && value[2] == 3 && value[3] == 7);
    CHECK(orre_probe_fixed_read() == UINT32_C(0x01020307));
    CHECK(orre_probe_guest_address(guest) == ORRE_MEM1_BASE);
    CHECK(orre_probe_guest_address(orre_probe_next(guest)) == ORRE_MEM1_BASE + 4);
    CHECK(orre_probe_null(NULL) == 1 && orre_probe_null(guest) == 0);
    const unsigned char floats[] = {0x3f, 0xc0, 0, 0, 0x40, 0x10, 0, 0}; /* 1.5 + 2.25 */
    memcpy(value, floats, sizeof(floats));
    CHECK(orre_probe_float_sum((float *)(uintptr_t)ORRE_MEM1_BASE) == 3.75f);
    CHECK(orre_guest_mem1(&window, ORRE_MEM1_BASE - 1, 1) == NULL);
    CHECK(orre_guest_mem1(&window, ORRE_MEM1_BASE + ORRE_MEM1_SIZE - 1, 2) == NULL);
    CHECK(orre_guest_mem1(&window, ORRE_MEM1_BASE, (size_t)-1) == NULL);
    CHECK(orre_guest_mem1(&window, ORRE_MEM1_BASE + ORRE_MEM1_SIZE - 1, 1) != NULL);
    snprintf(message, capacity, "静的変換・データ領域・バイト順・境界検査：%d項目成功。原作ゲームの実行は未実装です。", passed);
done:
    orre_guest_window_close(&window);
    return passed == 11;
#undef CHECK
}

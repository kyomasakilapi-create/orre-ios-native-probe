#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include "guest_window.h"
#include <stdio.h>
#include <string.h>
#include <errno.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#include <mach/mach_error.h>
_Static_assert(sizeof(vm_address_t) == 8, "64bitのDarwin VM APIが必要です");
#else
#include <sys/mman.h>
#include <unistd.h>
#endif

uint64_t orre_guest_base;
#define WINDOW_SIZE (UINT64_C(1) << 32)
static char window_error[512];
static uint64_t next_generation;

const char *orre_guest_window_error(void) { return window_error; }

#ifdef _WIN32
static const uint32_t reserve_starts[] = {
    0, ORRE_MEM1_BASE + ORRE_MAIN_SIZE, ORRE_MEM1_UNCACHED_BASE + ORRE_MAIN_SIZE,
};
static const uint64_t reserve_ends[] = {ORRE_MEM1_BASE, ORRE_MEM1_UNCACHED_BASE, WINDOW_SIZE};

static int map_windows_memory(OrreGuestWindow *window, uintptr_t base, HANDLE backing) {
    size_t reserved = 0;
    for (; reserved < sizeof(reserve_starts) / sizeof(reserve_starts[0]); ++reserved) {
        void *start = (void *)(base + reserve_starts[reserved]);
        SIZE_T size = (SIZE_T)(reserve_ends[reserved] - reserve_starts[reserved]);
        if (!VirtualAlloc(start, size, MEM_RESERVE, PAGE_NOACCESS)) break;
    }
    void *cached = NULL, *uncached = NULL;
    if (reserved == sizeof(reserve_starts) / sizeof(reserve_starts[0]))
        cached = MapViewOfFileEx(backing, FILE_MAP_WRITE, 0, 0, ORRE_MAIN_SIZE, (void *)(base + ORRE_MEM1_BASE));
    if (cached)
        uncached = MapViewOfFileEx(backing, FILE_MAP_WRITE, 0, 0, ORRE_MAIN_SIZE, (void *)(base + ORRE_MEM1_UNCACHED_BASE));
    if (uncached) {
        window->reservation = (void *)base;
        window->reservation_size = (size_t)WINDOW_SIZE;
        window->mem1 = cached;
        window->mem1_uncached = uncached;
        return 1;
    }
    DWORD error = GetLastError();
    if (cached) UnmapViewOfFile(cached);
    while (reserved) VirtualFree((void *)(base + reserve_starts[--reserved]), 0, MEM_RELEASE);
    SetLastError(error);
    return 0;
}
#endif

int orre_guest_window_open(OrreGuestWindow *window) {
    window_error[0] = 0;
    if (!window || orre_guest_base) {
        snprintf(window_error, sizeof(window_error), "データ領域の使用状態が不正です。");
        return 0;
    }
    memset(window, 0, sizeof(*window));
#ifdef _WIN32
    HANDLE backing = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, ORRE_MAIN_SIZE, NULL);
    if (!backing) {
        snprintf(window_error, sizeof(window_error), "CreateFileMapping MEM1: error=%lu", GetLastError());
        return 0;
    }
    /* 2つの共有ビューの間は予約し、スタック等のページだけを後からコミットする。 */
    for (int attempt = 0; attempt < 8; ++attempt) {
        void *candidate = VirtualAlloc(NULL, (SIZE_T)(2 * WINDOW_SIZE), MEM_RESERVE, PAGE_NOACCESS);
        if (!candidate) break;
        uintptr_t aligned = ((uintptr_t)candidate + WINDOW_SIZE - 1) & ~(uintptr_t)(WINDOW_SIZE - 1);
        if (!VirtualFree(candidate, 0, MEM_RELEASE)) break;
        if (map_windows_memory(window, aligned, backing)) break;
    }
    if (!window->reservation)
        snprintf(window_error, sizeof(window_error), "Windows MEM1共有ビュー: error=%lu", GetLastError());
    CloseHandle(backing);
    if (!window->reservation) return 0;
#elif defined(__APPLE__)
    /* 8GiBの仮予約で位置合わせしない。カーネルへ境界を直接指定する。
     * 移植版の32MiB窓の末尾まで（2GiB+32MiB）を予約する。
     * 既存領域を上書きせず、実行権限も要求しない。 */
    vm_address_t address = 0;
    vm_size_t reserve = (vm_size_t)ORRE_MEM1_BASE + ORRE_MAIN_SIZE;
    kern_return_t result = vm_map(mach_task_self(), &address, reserve, WINDOW_SIZE - 1,
                                      VM_FLAGS_ANYWHERE, MEMORY_OBJECT_NULL, 0, FALSE,
                                      VM_PROT_NONE, VM_PROT_READ | VM_PROT_WRITE, VM_INHERIT_NONE);
    if (result != KERN_SUCCESS) {
        snprintf(window_error, sizeof(window_error), "vm_map（2GiB+32MiB、4GiB境界）: %s (%d)", mach_error_string(result), result);
        return 0;
    }
    window->reservation = (void *)(uintptr_t)address;
    window->reservation_size = (size_t)reserve;
    result = vm_protect(mach_task_self(), address + ORRE_MEM1_BASE, ORRE_MAIN_SIZE,
                             FALSE, VM_PROT_READ | VM_PROT_WRITE);
    if (result == KERN_SUCCESS) {
        window->mem1 = (unsigned char *)(uintptr_t)(address + ORRE_MEM1_BASE);
        vm_address_t alias = address + ORRE_MEM1_UNCACHED_BASE;
        vm_prot_t current = VM_PROT_NONE, maximum = VM_PROT_NONE;
        result = vm_remap(mach_task_self(), &alias, ORRE_MAIN_SIZE, 0, VM_FLAGS_FIXED,
                          mach_task_self(), address + ORRE_MEM1_BASE, FALSE,
                          &current, &maximum, VM_INHERIT_NONE);
        if (result != KERN_SUCCESS) {
            snprintf(window_error, sizeof(window_error), "vm_remap MEM1: %s (%d)", mach_error_string(result), result);
        } else if (alias != address + ORRE_MEM1_UNCACHED_BASE ||
                   current != (VM_PROT_READ | VM_PROT_WRITE) || (maximum & VM_PROT_EXECUTE)) {
            vm_deallocate(mach_task_self(), alias, ORRE_MAIN_SIZE);
            snprintf(window_error, sizeof(window_error), "vm_remap MEM1の番地または保護属性が不正です。");
        } else {
            window->mem1_uncached = (unsigned char *)(uintptr_t)alias;
        }
    } else {
        snprintf(window_error, sizeof(window_error), "vm_protect MEM1: %s (%d)", mach_error_string(result), result);
    }
#else
    /* 共有マッピングで、同じMEM1の内容を両方のゲストアドレスから参照する。 */
    size_t reserve = (size_t)(2 * WINDOW_SIZE);
    void *candidate = mmap(NULL, reserve, PROT_NONE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (candidate == MAP_FAILED) {
        snprintf(window_error, sizeof(window_error), "mmap予約: %s (%d)", strerror(errno), errno);
        return 0;
    }
    uintptr_t start = (uintptr_t)candidate;
    uintptr_t aligned = (start + WINDOW_SIZE - 1) & ~(uintptr_t)(WINDOW_SIZE - 1);
    size_t before = (size_t)(aligned - start);
    size_t after = reserve - before - (size_t)WINDOW_SIZE;
    if (before) munmap(candidate, before);
    if (after) munmap((void *)(aligned + WINDOW_SIZE), after);
    window->reservation = (void *)aligned;
    window->reservation_size = (size_t)WINDOW_SIZE;
    int backing = memfd_create("orre-mem1", MFD_CLOEXEC);
    if (backing >= 0 && ftruncate(backing, ORRE_MAIN_SIZE) == 0) {
        void *cached = mmap((void *)(aligned + ORRE_MEM1_BASE), ORRE_MAIN_SIZE,
                            PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, backing, 0);
        if (cached != MAP_FAILED) {
            window->mem1 = cached;
            void *uncached = mmap((void *)(aligned + ORRE_MEM1_UNCACHED_BASE), ORRE_MAIN_SIZE,
                                  PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, backing, 0);
            if (uncached != MAP_FAILED) window->mem1_uncached = uncached;
        }
    }
    if (!window->mem1_uncached) {
        int error = errno;
        snprintf(window_error, sizeof(window_error), "Linux MEM1共有マッピング: %s (%d)", strerror(error), error);
    }
    if (backing >= 0) close(backing);
#endif
    if (window->mem1_uncached) {
#ifdef _WIN32
        window->extra = VirtualAlloc((unsigned char *)window->reservation + ORRE_EXTRA_BASE,
                                    ORRE_EXTRA_SIZE, MEM_COMMIT, PAGE_READWRITE);
        if (!window->extra) snprintf(window_error, sizeof(window_error), "VirtualAlloc追加データ: error=%lu", GetLastError());
#elif defined(__APPLE__)
        result = vm_protect(mach_task_self(), (vm_address_t)(uintptr_t)window->reservation + ORRE_EXTRA_BASE,
                            ORRE_EXTRA_SIZE, FALSE, VM_PROT_READ | VM_PROT_WRITE);
        if (result == KERN_SUCCESS) window->extra = (unsigned char *)window->reservation + ORRE_EXTRA_BASE;
        else snprintf(window_error, sizeof(window_error), "vm_protect追加データ: %s (%d)", mach_error_string(result), result);
#else
        unsigned char *extra = (unsigned char *)window->reservation + ORRE_EXTRA_BASE;
        if (mprotect(extra, ORRE_EXTRA_SIZE, PROT_READ | PROT_WRITE) == 0) window->extra = extra;
        else snprintf(window_error, sizeof(window_error), "mprotect追加データ: %s (%d)", strerror(errno), errno);
#endif
    }
    if (window->mem1 && window->extra) {
        unsigned char *stack = (unsigned char *)window->reservation + ORRE_STACK_BASE + ORRE_STACK_GUARD;
        size_t size = ORRE_STACK_SIZE - 2 * ORRE_STACK_GUARD;
#ifdef _WIN32
        window->stack = VirtualAlloc(stack, size, MEM_COMMIT, PAGE_READWRITE);
        if (!window->stack) snprintf(window_error, sizeof(window_error), "VirtualAllocスタック: error=%lu", GetLastError());
#elif defined(__APPLE__)
        result = vm_protect(mach_task_self(), (vm_address_t)(uintptr_t)stack, size, FALSE, VM_PROT_READ | VM_PROT_WRITE);
        if (result == KERN_SUCCESS) window->stack = stack;
        else snprintf(window_error, sizeof(window_error), "vm_protectスタック: %s (%d)", mach_error_string(result), result);
#else
        if (mprotect(stack, size, PROT_READ | PROT_WRITE) == 0) window->stack = stack;
        else snprintf(window_error, sizeof(window_error), "mprotectスタック: %s (%d)", strerror(errno), errno);
#endif
    }
    if (!window->mem1 || !window->mem1_uncached || !window->extra || !window->stack) {
        orre_guest_window_close(window);
        return 0;
    }
    orre_guest_base = (uint64_t)(uintptr_t)window->reservation;
    window->generation = ++next_generation;
    return 1;
}

void orre_guest_window_close(OrreGuestWindow *window) {
    if (!window || !window->reservation) return;
    if (window->stack_in_use || window->runtime_users || window->thread_stack_leases) {
        snprintf(window_error, sizeof(window_error), "スタックまたはランタイムが使用中のゲスト領域を解放できません。");
        return;
    }
    if (orre_guest_base == (uint64_t)(uintptr_t)window->reservation) orre_guest_base = 0;
#ifdef _WIN32
    UnmapViewOfFile(window->mem1_uncached);
    UnmapViewOfFile(window->mem1);
    for (size_t i = 0; i < sizeof(reserve_starts) / sizeof(reserve_starts[0]); ++i)
        VirtualFree((void *)((uintptr_t)window->reservation + reserve_starts[i]), 0, MEM_RELEASE);
#elif defined(__APPLE__)
    if (window->locked_cache)
        vm_deallocate(mach_task_self(), (vm_address_t)(uintptr_t)window->locked_cache, ORRE_LOCKED_CACHE_SIZE);
    if (window->mem1_uncached)
        vm_deallocate(mach_task_self(), (vm_address_t)(uintptr_t)window->mem1_uncached, ORRE_MAIN_SIZE);
    vm_deallocate(mach_task_self(), (vm_address_t)(uintptr_t)window->reservation, window->reservation_size);
#else
    munmap(window->reservation, window->reservation_size);
#endif
    memset(window, 0, sizeof(*window));
}

int orre_guest_enable_locked_cache(OrreGuestWindow *window) {
    if (!window || !window->generation || orre_guest_base != (uintptr_t)window->reservation) return 0;
    if (window->locked_cache) return 1;
    unsigned char *target = (unsigned char *)((uintptr_t)window->reservation + ORRE_LOCKED_CACHE_BASE);
#ifdef _WIN32
    if (VirtualAlloc(target, ORRE_LOCKED_CACHE_SIZE, MEM_COMMIT, PAGE_READWRITE) != target) return 0;
#elif defined(__APPLE__)
    // 実機で検証済みのMEM1予約長を維持し、ロックドキャッシュだけ別に確保する。
    // VM_FLAGS_OVERWRITEを付けないため、使用中のアドレスに重なれば確保は失敗する。
    vm_address_t address = (vm_address_t)(uintptr_t)target;
    if (vm_map(mach_task_self(), &address, ORRE_LOCKED_CACHE_SIZE, 0, VM_FLAGS_FIXED,
               MEMORY_OBJECT_NULL, 0, FALSE, VM_PROT_READ | VM_PROT_WRITE,
               VM_PROT_READ | VM_PROT_WRITE, VM_INHERIT_NONE) != KERN_SUCCESS) return 0;
#else
    if (mprotect(target, ORRE_LOCKED_CACHE_SIZE, PROT_READ | PROT_WRITE)) return 0;
#endif
    window->locked_cache = target;
    return 1;
}

void *orre_guest_mem1(OrreGuestWindow *window, uint32_t address, size_t length) {
    if (!window || !window->mem1 || address < ORRE_MEM1_BASE) return NULL;
    uint32_t offset = address - ORRE_MEM1_BASE;
    if (offset > ORRE_MEM1_SIZE || length > ORRE_MEM1_SIZE - offset) return NULL;
    return window->mem1 + offset;
}

uint32_t orre_guest_low_alloc(OrreGuestWindow *window, uint32_t length) {
    if (!window || !window->generation || !length ||
        orre_guest_base != (uint64_t)(uintptr_t)window->reservation) return 0;
    const uint32_t start = window->low_next ? window->low_next : ORRE_LOW_BASE;
    const uint64_t rounded = ((uint64_t)length + ORRE_LOW_PAGE - 1) & ~((uint64_t)ORRE_LOW_PAGE - 1);
    if (rounded > ORRE_MEM1_BASE - start) return 0;
    unsigned char *memory = (unsigned char *)window->reservation + start;
#ifdef _WIN32
    if (VirtualAlloc(memory, (SIZE_T)rounded, MEM_COMMIT, PAGE_READWRITE) != memory) return 0;
#elif defined(__APPLE__)
    if (vm_protect(mach_task_self(), (vm_address_t)(uintptr_t)memory, (vm_size_t)rounded,
                   FALSE, VM_PROT_READ | VM_PROT_WRITE) != KERN_SUCCESS) return 0;
#else
    if (mprotect(memory, (size_t)rounded, PROT_READ | PROT_WRITE)) return 0;
#endif
    const uint32_t end = start + (uint32_t)rounded;
    for (uint32_t page = (start - ORRE_LOW_BASE) / ORRE_LOW_PAGE;
         page < (end - ORRE_LOW_BASE) / ORRE_LOW_PAGE; ++page) {
        window->low_pages[page / 64] |= UINT64_C(1) << (page % 64);
    }
    // 固定版と同じく、確保範囲の間に読み書きできない64KiBを残す。
    window->low_next = end == ORRE_MEM1_BASE ? end : end + ORRE_LOW_PAGE;
    return start;
}

static void *low_data(OrreGuestWindow *window, uint32_t address, size_t length) {
    if (length > ORRE_MEM1_BASE - address || !window->reservation) return NULL;
    const uint32_t offset = address - ORRE_LOW_BASE;
    const uint32_t last = (offset + (length ? (uint32_t)length - 1 : 0)) / ORRE_LOW_PAGE;
    for (uint32_t page = offset / ORRE_LOW_PAGE; page <= last; ++page) {
        if (!(window->low_pages[page / 64] & (UINT64_C(1) << (page % 64)))) return NULL;
    }
    return (unsigned char *)window->reservation + address;
}

void *orre_guest_data(OrreGuestWindow *window, uint32_t address, size_t length) {
    if (!window) return NULL;
    if (address >= ORRE_LOCKED_CACHE_BASE) {
        uint32_t offset = address - ORRE_LOCKED_CACHE_BASE;
        if (!window->locked_cache || offset > ORRE_LOCKED_CACHE_SIZE ||
            length > ORRE_LOCKED_CACHE_SIZE - offset) return NULL;
        return window->locked_cache + offset;
    }
    if (address >= ORRE_MEM1_BASE) return orre_guest_main(window, address, length);
    if (address >= ORRE_LOW_BASE) return low_data(window, address, length);
    if (!window->extra || address < ORRE_EXTRA_BASE) return NULL;
    uint32_t offset = address - ORRE_EXTRA_BASE;
    if (offset > ORRE_EXTRA_SIZE || length > ORRE_EXTRA_SIZE - offset) return NULL;
    return window->extra + offset;
}
void *orre_guest_main(OrreGuestWindow *window,uint32_t address,size_t length) {
    if (!window || address < ORRE_MEM1_BASE) return NULL;
    int uncached = address >= ORRE_MEM1_UNCACHED_BASE;
    uint32_t offset = address - (uncached ? ORRE_MEM1_UNCACHED_BASE : ORRE_MEM1_BASE);
    unsigned char *memory = uncached ? window->mem1_uncached : window->mem1;
    if (!memory || offset > ORRE_MAIN_SIZE || length > ORRE_MAIN_SIZE - offset) return NULL;
    return memory + offset;
}

#ifndef ORRE_RUNTIME_BUILD
extern uint32_t orre_probe_add(uint32_t *, uint32_t);
extern uint32_t orre_probe_guest_address(void *);
extern uint32_t *orre_probe_next(uint32_t *);
extern float orre_probe_float_sum(const float *);
extern uint32_t orre_probe_null(void *);
extern uint32_t orre_probe_fixed_read(void);

int orre_native_self_test(char *message, size_t capacity) {
    OrreGuestWindow window;
    if (!orre_guest_window_open(&window)) {
        snprintf(message, capacity, "ゲストメモリーの確保に失敗しました。\n%s", orre_guest_window_error());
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
#endif

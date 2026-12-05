#ifndef ORRE_GUEST_WINDOW_H
#define ORRE_GUEST_WINDOW_H
#include <stddef.h>
#include <stdint.h>

#define ORRE_MEM1_BASE UINT32_C(0x80000000)
#define ORRE_MEM1_UNCACHED_BASE UINT32_C(0xc0000000)
#define ORRE_MEM1_SIZE UINT32_C(0x01800000)
#define ORRE_MAIN_SIZE UINT32_C(0x02000000)
#define ORRE_EXTRA_BASE UINT32_C(0x10000000)
#define ORRE_EXTRA_SIZE UINT32_C(0x01000000)
#define ORRE_STACK_BASE UINT32_C(0x20000000)
#define ORRE_STACK_SIZE UINT32_C(0x00400000)
#define ORRE_STACK_GUARD UINT32_C(0x00004000)
#define ORRE_THREAD_STACK_BASE UINT32_C(0x22000000)
#define ORRE_THREAD_STACK_SLOT UINT32_C(0x00100000)
#define ORRE_THREAD_STACK_COUNT 16u
#define ORRE_LOW_BASE UINT32_C(0x70000000)
#define ORRE_LOW_PAGE UINT32_C(0x00010000)
#define ORRE_LOW_BITMAP_WORDS ((ORRE_MEM1_BASE - ORRE_LOW_BASE) / ORRE_LOW_PAGE / 64u)
#define ORRE_LOCKED_CACHE_BASE UINT32_C(0xe0000000)
#define ORRE_LOCKED_CACHE_SIZE UINT32_C(0x00004000)

typedef struct {
    void *reservation;
    size_t reservation_size;
    unsigned char *mem1;
    unsigned char *mem1_uncached;
    unsigned char *extra;
    uint64_t generation;
    unsigned char *stack;
    int stack_in_use;
    uint32_t runtime_users;
    uint32_t thread_stack_leases;
    uint32_t low_next;
    uint32_t aram_address;
    unsigned char *locked_cache;
    uint64_t low_pages[ORRE_LOW_BITMAP_WORDS];
} OrreGuestWindow;

/* 単一ゲーム・単一インスタンスの技術検証用。ゲームの途中で変更しない。 */
extern uint64_t orre_guest_base;
int orre_guest_window_open(OrreGuestWindow *window);
const char *orre_guest_window_error(void);
void orre_guest_window_close(OrreGuestWindow *window);
void *orre_guest_mem1(OrreGuestWindow *window, uint32_t address, size_t length);
/* 32MiBのMEM1共有ビューをゲストの番地どおり返す。ディスク配置は個別に24MiBを検査する。 */
void *orre_guest_main(OrreGuestWindow *window, uint32_t address, size_t length);
void *orre_guest_data(OrreGuestWindow *window, uint32_t address, size_t length);
uint32_t orre_guest_low_alloc(OrreGuestWindow *window, uint32_t length);
int orre_guest_enable_locked_cache(OrreGuestWindow *window);
/* 実際にbefixを通した静的関数を呼び、メモリー表現とABIを確認する。 */
int orre_native_self_test(char *message, size_t message_size);
#endif

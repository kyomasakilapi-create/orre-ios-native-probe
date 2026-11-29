#ifndef ORRE_GUEST_WINDOW_H
#define ORRE_GUEST_WINDOW_H
#include <stddef.h>
#include <stdint.h>

#define ORRE_MEM1_BASE UINT32_C(0x80000000)
#define ORRE_MEM1_SIZE UINT32_C(0x01800000)

typedef struct {
    void *reservation;
    size_t reservation_size;
    unsigned char *mem1;
} OrreGuestWindow;

/* 単一ゲーム・単一インスタンスの技術検証用。ゲームの途中で変更しない。 */
extern uint64_t orre_guest_base;
int orre_guest_window_open(OrreGuestWindow *window);
const char *orre_guest_window_error(void);
void orre_guest_window_close(OrreGuestWindow *window);
void *orre_guest_mem1(OrreGuestWindow *window, uint32_t address, size_t length);
/* 実際にbefixを通した静的関数を呼び、メモリー表現とABIを確認する。 */
int orre_native_self_test(char *message, size_t message_size);
#endif

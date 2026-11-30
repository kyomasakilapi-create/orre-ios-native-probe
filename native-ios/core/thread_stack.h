#ifndef ORRE_THREAD_STACK_H
#define ORRE_THREAD_STACK_H
#include "guest_access.h"
typedef struct {
    OrreGuestWindow *window;
    uint64_t generation;
    uint32_t slot, address;
    unsigned char *base;
    size_t size;
    int running;
} OrreThreadStack;
/* 生成・解放は所有側で直列化する。running中の解放と領域全体の解放を拒否する。
 * 貸出中は構造体を保持し、複製しない。両端16KiBはアクセス不可。 */
int orre_thread_stack_acquire(OrreGuestWindow *window,OrreThreadStack *stack,char *error,size_t capacity);
int orre_thread_stack_release(OrreThreadStack *stack,char *error,size_t capacity);
#endif

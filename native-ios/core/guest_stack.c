#include "guest_stack.h"
#include <stdio.h>
#if defined(__APPLE__) && defined(__aarch64__)
extern void *orre_call_guest_stack(void *top, OrreStackFunction callback, void *argument);
#endif
int orre_guest_stack_call(OrreGuestWindow *window, OrreStackFunction callback, void *argument,
                         void **result, char *error, size_t capacity) {
    if (result) *result = NULL;
    if (!window || !window->stack || !callback || !result || window->stack_in_use ||
        orre_guest_base != (uint64_t)(uintptr_t)window->reservation) {
        snprintf(error, capacity, "ゲストスタックの状態・実体・再入条件が不正です。"); return 0;
    }
#if defined(__APPLE__) && defined(__aarch64__)
    void *top = (unsigned char *)window->reservation + ORRE_STACK_BASE + ORRE_STACK_SIZE - ORRE_STACK_GUARD;
    window->stack_in_use = 1;
    *result = orre_call_guest_stack(top, callback, argument);
    window->stack_in_use = 0;
    return 1;
#else
    (void)argument;
    snprintf(error, capacity, "実スタックの切替はApple ARM64専用です。他のABIでは実行しません。"); return 0;
#endif
}

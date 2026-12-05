#include "guest_stack.h"
#include <stdio.h>
#if defined(__APPLE__) && defined(__aarch64__)
extern void *orre_call_guest_stack(void *top, OrreStackFunction callback, void *argument);
#endif
#if defined(ORRE_WINDOWS_RUNTIME) && defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
#include "guest_stack_win64.h"
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdlib.h>

typedef struct {
    void *native_frame;
    NT_TIB *tib;
    void *top;
    void *base;
    int worker;
} OrreWin64Stack;

_Static_assert(offsetof(OrreWin64Stack, native_frame) == 0 && offsetof(OrreWin64Stack, tib) == 8 &&
               offsetof(OrreWin64Stack, top) == 16 && offsetof(OrreWin64Stack, base) == 24,
               "guest_stack_win64.S");
_Static_assert(offsetof(NT_TIB, StackBase) == 8 && offsetof(NT_TIB, StackLimit) == 16, "NT_TIB x64");

static _Thread_local OrreWin64Stack *active_stack;
extern void *orre_win64_enter_stack(OrreWin64Stack *stack, OrreStackFunction callback, void *argument);
extern _Noreturn void orre_win64_leave_stack(void *native_frame);

const char *orre_win64_nonlocal_stack_error(void) {
    PROCESS_MITIGATION_USER_SHADOW_STACK_POLICY policy = {0};
    if (!GetProcessMitigationPolicy(GetCurrentProcess(), ProcessUserShadowStackPolicy, &policy, sizeof policy))
        return "Windowsのシャドウスタック設定を取得できません。";
    if (policy.EnableUserShadowStack)
        return "Windowsのシャドウスタック有効時は非ローカルなスタック切替に対応していません。";
    return NULL;
}

int orre_win64_stack_call(void *base, size_t size, OrreStackFunction callback, void *argument,
                         void **result, int worker) {
    const uintptr_t bottom = (uintptr_t)base;
    if (active_stack || !bottom || (bottom & 15) || (size & 15) || size < 64 || size > UINTPTR_MAX - bottom ||
        !callback || !result) return 0;
    OrreWin64Stack stack = {NULL, (NT_TIB *)NtCurrentTeb(), (void *)(bottom + size), base, worker};
    active_stack = &stack;
    *result = orre_win64_enter_stack(&stack, callback, argument);
    active_stack = NULL;
    return 1;
}

_Noreturn void orre_win64_stack_exit(void) {
    // スケジューラーがロックとそれ自身の状態を片づけた後、ワーカーの終了だけに使う。
    if (!active_stack || !active_stack->worker || !active_stack->native_frame) abort();
    orre_win64_leave_stack(active_stack->native_frame);
}
#endif

int orre_guest_stack_call(OrreGuestWindow *window, OrreStackFunction callback, void *argument,
                         void **result, char *error, size_t capacity) {
    if (result) *result = NULL;
    if (!window || !window->stack || !callback || !result || window->stack_in_use ||
        orre_guest_base != (uint64_t)(uintptr_t)window->reservation) {
        if (error && capacity) snprintf(error, capacity, "ゲストスタックの状態・実体・再入条件が不正です。");
        return 0;
    }
#if defined(__APPLE__) && defined(__aarch64__)
    void *top = (unsigned char *)window->reservation + ORRE_STACK_BASE + ORRE_STACK_SIZE - ORRE_STACK_GUARD;
    window->stack_in_use = 1;
    *result = orre_call_guest_stack(top, callback, argument);
    window->stack_in_use = 0;
    return 1;
#elif defined(ORRE_WINDOWS_RUNTIME) && defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
    const size_t writable = ORRE_STACK_SIZE - 2 * ORRE_STACK_GUARD;
    const size_t offset = ORRE_STACK_BASE + ORRE_STACK_GUARD;
    if (!window->generation || !window->reservation || window->reservation_size < offset + writable ||
        window->stack != (unsigned char *)window->reservation + offset) {
        if (error && capacity) snprintf(error, capacity, "ゲストスタックの範囲が不正です。");
        return 0;
    }
    window->stack_in_use = 1;
    const int called = orre_win64_stack_call(window->stack, writable, callback, argument, result, 0);
    window->stack_in_use = 0;
    if (!called && error && capacity) snprintf(error, capacity, "ゲストスタックへ切り替えできません。");
    return called;
#else
    (void)argument;
    if (error && capacity) snprintf(error, capacity, "実スタックの切替はApple ARM64専用です。他のABIでは実行しません。");
    return 0;
#endif
}

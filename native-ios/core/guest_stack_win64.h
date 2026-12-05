#ifndef ORRE_GUEST_STACK_WIN64_H
#define ORRE_GUEST_STACK_WIN64_H

#if defined(ORRE_WINDOWS_RUNTIME) && defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
#include "guest_stack.h"

const char *orre_win64_nonlocal_stack_error(void);
int orre_win64_stack_call(void *base, size_t size, OrreStackFunction callback, void *argument,
                         void **result, int worker);
_Noreturn void orre_win64_stack_exit(void);
#endif

#endif

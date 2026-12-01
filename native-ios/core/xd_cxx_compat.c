#include "runtime_core.h"
#include <stdlib.h>
#include <string.h>

uint32_t __copy(void *destination, const void *source, uint32_t size) {
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t address;
    if (!runtime || !orre_guest_logical(runtime->window, destination, &address)) abort();
    if (!size) return address;
    void *dst = orre_guest_pointer(runtime->window, address, size);
    const void *src = orre_guest_checked(runtime->window, source, size, NULL);
    if (!dst || !src) abort();
    memmove(dst, src, size);
    return address;
}

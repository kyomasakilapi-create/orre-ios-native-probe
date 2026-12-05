#include "runtime_core.h"
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#if !defined(_WIN32) || !defined(__x86_64__)
#error "This formatter is specific to the Windows x64 variadic ABI"
#endif

int32_t orre_xd_win64_vsprintf(char *destination, uint32_t capacity, const char *format, const void *guest_va) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime || (capacity != 256 && capacity != 512)) return -1;
    OrreGuestWindow *window = runtime->window;
    char *output = orre_guest_checked(window, destination, capacity, NULL);
    if (!output) return -1;

    uint32_t header[4];
    const void *raw = orre_guest_checked(window, guest_va, sizeof header, NULL);
    if (raw) {
        // The Win64 lowering stores a little-endian x32 header containing a pointer to native 8-byte slots.
        memcpy(header, raw, sizeof header);
        const uint32_t slot_address = header[2];
        const int stack = (slot_address >= ORRE_STACK_BASE &&
                           slot_address < ORRE_STACK_BASE + ORRE_STACK_SIZE) ||
                          (slot_address >= ORRE_THREAD_STACK_BASE &&
                           slot_address < ORRE_THREAD_STACK_BASE + ORRE_THREAD_STACK_COUNT * ORRE_THREAD_STACK_SLOT);
        if (header[0] == 48 && header[1] == 176 && !header[3] && stack && !(slot_address & 7)) {
            char checked_format[1024];
            va_list arguments = orre_guest_pointer(window, slot_address, 8);
            if (arguments && orre_guest_string(window, format, checked_format, sizeof checked_format))
                return vsnprintf(output, capacity, checked_format, arguments);
        }
    }
    output[0] = 0;
    return -1;
}

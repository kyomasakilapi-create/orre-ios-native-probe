#include "os_threads.h"
#include <stdlib.h>

void orre_gc6e01_OSCreateThread_void(void *thread, void *entry, void *parameter, void *stack,
                                    uint32_t size, int32_t priority, uint16_t attribute) {
    (void)OSCreateThread(thread, entry, parameter, stack, size, priority, attribute);
}

void orre_gc6e01_OSCreateThread_void_word(void *thread, void *entry, void *parameter, void *stack,
                                         uint32_t size, int32_t priority, uint32_t attribute) {
    (void)OSCreateThread(thread, entry, parameter, stack, size, priority, (uint16_t)attribute);
}

void orre_gc6e01_OSResumeThread_void(void *thread) {
    (void)OSResumeThread(thread);
}

void orre_gc6e01_OSEnableScheduler_void(void) {
    (void)OSEnableScheduler();
}

void orre_gc6e01_OSSetThreadPriority_void(void *thread, int32_t priority) {
    (void)OSSetThreadPriority(thread, priority);
}

uint32_t orre_gc6e01_OSGetCurrentThread_word(void) {
    return (uint32_t)(uintptr_t)OSGetCurrentThread();
}

void orre_gc6e01_OSSetIdleFunction_clear(uint32_t entry, uint32_t parameter, uint32_t stack, uint32_t size) {
    /* GC6E01の起動口にある全引数0の解除だけをこのABIで受ける。 */
    if (entry || parameter || stack || size) abort();
    (void)OSSetIdleFunction(NULL, NULL, NULL, 0);
}

void orre_gc6e01_fn_800A1E54_discard(void *thread, uint32_t output) {
    if (output) abort();
    (void)OSJoinThread(thread, NULL);
}

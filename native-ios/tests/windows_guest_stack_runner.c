#include "guest_access.h"
#include "guest_stack.h"
#include <stdio.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

extern uint32_t orre_probe_guest_address(void *pointer);
extern uint32_t orre_probe_add(uint32_t *word, uint32_t amount);

typedef struct {
    OrreGuestWindow *window;
    uint32_t stack_word;
    int passed;
} StackFixture;

static void *on_guest_stack(void *argument) {
    StackFixture *fixture = argument;
    const NT_TIB *bounds = (const NT_TIB *)NtCurrentTeb();
    const size_t capacity = ORRE_STACK_SIZE - 2 * ORRE_STACK_GUARD;
    volatile unsigned char pages[64 * 1024];
    for (size_t i = 0; i < sizeof pages; i += 4096)
        pages[i] = (unsigned char)(i / 4096);
    uint32_t local;
    if (bounds->StackBase != fixture->window->stack + capacity ||
        bounds->StackLimit != fixture->window->stack ||
        !orre_guest_logical(fixture->window, (const void *)pages, &local) ||
        orre_guest_pointer(fixture->window, local, sizeof pages) != (const void *)pages ||
        orre_probe_guest_address((void *)pages) != local || pages[60 * 1024] != 15)
        return NULL;

    unsigned char *word = orre_guest_mem1(fixture->window, ORRE_MEM1_BASE + 0x4000, sizeof(uint32_t));
    if (!word) return NULL;
    orre_write_be32(word, 0x10203040);
    if (orre_probe_add((uint32_t *)word, 2) != 0x10203042 || orre_read_be32(word) != 0x10203042)
        return NULL;

    fixture->stack_word = local;
    fixture->passed = 1;
    return argument;
}

int main(void) {
    OrreGuestWindow window = {0};
    if (!orre_guest_window_open(&window)) {
        puts(orre_guest_window_error());
        return 1;
    }
    const NT_TIB *bounds = (const NT_TIB *)NtCurrentTeb();
    void *const host_base = bounds->StackBase;
    void *const host_limit = bounds->StackLimit;
    int ok = orre_guest_base > UINT32_MAX;
    for (unsigned attempt = 0; attempt < 2 && ok; ++attempt) {
        StackFixture fixture = {.window = &window};
        char error[256] = {0};
        void *returned = NULL;
        ok = orre_guest_stack_call(&window, on_guest_stack, &fixture, &returned, error, sizeof error) &&
            returned == &fixture && fixture.passed && !window.stack_in_use &&
            fixture.stack_word >= ORRE_STACK_BASE + ORRE_STACK_GUARD &&
            bounds->StackBase == host_base && bounds->StackLimit == host_limit;
        if (!ok) fprintf(stderr, "Windows guest stack check failed: %s\n", error);
    }
    orre_guest_window_close(&window);
    if (ok) puts("PASS: Win64 guest stack probing, converted loads/stores and restoration");
    return ok ? 0 : 1;
}

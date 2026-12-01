#include "runtime_core.h"
#include "function_dispatch.h"
#include <stdlib.h>
#include <string.h>

enum { GS_THREADS = 20, GS_STACK_SIZE = 512 * 1024, GS_CONTEXT_WORDS = 20 };

typedef struct {
    void *stack_pointer;
    void *scheduler_stack_pointer;
    uint32_t guest, stack, entry, exit;
    uint32_t arguments[8];
    int ended, executing;
    const int *native_owner;
} XdGsThread;

typedef struct {
    XdGsThread slots[GS_THREADS];
    XdGsThread *running;
} XdGsThreads;

void orre_gs_swap(void **from, void *const *to);
void orre_gs_context_start(void);
uintptr_t orre_gs_call_words(OrreNativeFunction function, const uintptr_t *arguments);
static _Thread_local int native_thread_identity;

static OrreRuntime *runtime(void) {
    OrreRuntime *current = orre_runtime_current();
    if (!current) abort();
    return current;
}

static uint32_t guest_word(OrreRuntime *current, const void *pointer) {
    uint32_t address;
    if (!orre_guest_logical(current->window, pointer, &address)) abort();
    return address;
}

static XdGsThread *find(XdGsThreads *threads, uint32_t address) {
    if (!threads || !address) return NULL;
    for (size_t i = 0; i < GS_THREADS; ++i)
        if (threads->slots[i].guest == address) return &threads->slots[i];
    return NULL;
}

uint32_t orre_game_call_words(uint32_t entry, const uint32_t *words) {
    OrreRuntime *current = runtime();
    const char *signature = orre_dispatch_word_signature(entry);
    if (!signature || !*signature) abort();
    uintptr_t arguments[8] = {0};
    for (size_t i = 0; signature[i + 1]; ++i) {
        if (i >= 8) abort();
        switch (signature[i + 1]) {
        case 'i':
            arguments[i] = words[i];
            break;
        case 'p':
            // 原作の引数はゲストアドレス。コードの論理IDも同じ規則で渡せる。
            if (words[i]) arguments[i] = (uintptr_t)current->window->reservation + words[i];
            break;
        default:
            abort();
        }
    }
    uintptr_t result = orre_gs_call_words(colo_fn_host(entry), arguments);
    switch (*signature) {
    case 'v': return 0;
    case 'i': return (uint32_t)result;
    case 'p': return guest_word(current, (const void *)result);
    default: abort();
    }
}

static void run_entry(XdGsThread *thread) {
    const uint32_t result = orre_game_call_words(thread->entry, thread->arguments);
    thread->ended = 1;
    if (thread->exit) {
        const uint32_t args[8] = {result};
        (void)orre_game_call_words(thread->exit, args);
    }
    orre_gs_swap(&thread->stack_pointer, &thread->scheduler_stack_pointer);
    abort();
}

void PortGSthread_Create(void *object, void *entry, void *exit, uint32_t stack_size) {
    OrreRuntime *current = runtime();
    if (!object || !entry || !orre_guest_checked(current->window, object, 1, NULL) || stack_size > GS_STACK_SIZE) abort();
    XdGsThreads *threads = current->xd_gs_threads;
    if (!threads) {
        threads = calloc(1, sizeof *threads);
        if (!threads) abort();
        current->xd_gs_threads = threads;
    }
    const uint32_t address = guest_word(current, object);
    XdGsThread *thread = find(threads, address);
    if (!thread) {
        for (size_t i = 0; i < GS_THREADS; ++i) {
            if (!threads->slots[i].guest && !threads->slots[i].executing) {
                thread = &threads->slots[i];
                break;
            }
        }
    }
    if (!thread || thread->executing) abort();
    const uint32_t stack = thread->stack ? thread->stack : orre_guest_low_alloc(current->window, GS_STACK_SIZE);
    if (!stack) abort();
    *thread = (XdGsThread){.guest=address, .stack=stack, .entry=guest_word(current, entry), .exit=guest_word(current, exit)};
}

void PortGSthread_SetArg(void *object, int32_t index, uint32_t word) {
    OrreRuntime *current = runtime();
    XdGsThread *thread = find(current->xd_gs_threads, guest_word(current, object));
    if (!thread || (uint32_t)index >= 8) return;
    thread->arguments[index] = word;
}

void PortGSthread_Run(void *object) {
    OrreRuntime *current = runtime();
    XdGsThreads *threads = current->xd_gs_threads;
    XdGsThread *thread = find(threads, guest_word(current, object));
    if (!thread || thread->executing) abort();
    if (thread->ended) return;
    if (!thread->stack_pointer) {
        uintptr_t *registers = orre_guest_pointer(current->window,
            thread->stack + GS_STACK_SIZE - GS_CONTEXT_WORDS * sizeof(uintptr_t), GS_CONTEXT_WORDS * sizeof(uintptr_t));
        if (!registers) abort();
        memset(registers, 0, GS_CONTEXT_WORDS * sizeof *registers);
        registers[0] = (uintptr_t)run_entry;  // x19
        registers[1] = (uintptr_t)thread;     // x20
        registers[11] = (uintptr_t)orre_gs_context_start; // x30
        thread->stack_pointer = registers;
        thread->native_owner = &native_thread_identity;
    } else if (thread->native_owner != &native_thread_identity) {
        abort();
    }
    XdGsThread *previous = threads->running;
    threads->running = thread;
    thread->executing = 1;
    ++current->dependents;
    orre_gs_swap(&thread->scheduler_stack_pointer, &thread->stack_pointer);
    --current->dependents;
    thread->executing = 0;
    threads->running = previous;
}

void PortGSthread_SwitchToScheduler(void) {
    XdGsThreads *threads = runtime()->xd_gs_threads;
    if (threads && threads->running) {
        XdGsThread *thread = threads->running;
        orre_gs_swap(&thread->stack_pointer, &thread->scheduler_stack_pointer);
    }
}

void PortGSthread_Destroy(void *object) {
    OrreRuntime *current = runtime();
    XdGsThread *thread = find(current->xd_gs_threads, guest_word(current, object));
    if (thread) {
        thread->guest = 0;
        thread->ended = 1;
    }
}

int orre_gs_entry_active(uint32_t entry) {
    OrreRuntime *current = orre_runtime_current();
    XdGsThreads *threads = current ? current->xd_gs_threads : NULL;
    if (!threads) return 0;
    for (size_t i = 0; i < GS_THREADS; ++i) {
        const XdGsThread *thread = &threads->slots[i];
        if (thread->guest && thread->stack_pointer && !thread->ended && thread->entry == entry) return 1;
    }
    return 0;
}

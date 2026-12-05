#include "runtime_core.h"
#include "function_dispatch.h"
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#if !defined(ORRE_WINDOWS_RUNTIME) || !defined(__x86_64__)
#error "The Windows GS scheduler requires ORRE_WINDOWS_RUNTIME and x86-64"
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#endif

enum { GS_THREADS = 20, GS_STACK_SIZE = 512 * 1024 };

typedef struct {
    void *stack_pointer;
#if defined(_WIN32)
    void *stack_base, *stack_limit;
#endif
} XdGsContext;

typedef struct {
    XdGsContext context, scheduler;
    uint32_t guest, stack, entry, exit;
    uint32_t arguments[8];
    int ended, executing;
    const int *native_owner;
} XdGsThread;

typedef struct {
    XdGsThread slots[GS_THREADS];
    XdGsThread *running;
} XdGsThreads;

void orre_gs_swap(XdGsContext *from, const XdGsContext *to);
#if defined(_WIN32)
_Static_assert(offsetof(XdGsContext, stack_base) == 8 && offsetof(XdGsContext, stack_limit) == 16,
               "Win64 GS context");
void orre_gs_context_init(XdGsContext *context, void *base, void *top,
                          void (*entry)(XdGsThread *), XdGsThread *thread);
#else
void orre_gs_context_start(void);
#endif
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
    orre_gs_swap(&thread->context, &thread->scheduler);
    abort();
}

static void prepare_context(OrreRuntime *current, XdGsThread *thread) {
#if defined(_WIN32)
    // ソフトウェアでのスタック切替は、CETのシャドウスタックを切り替えられない。
    PROCESS_MITIGATION_USER_SHADOW_STACK_POLICY policy = {0};
    const char *reason = NULL;
    if (!GetProcessMitigationPolicy(GetCurrentProcess(), ProcessUserShadowStackPolicy,
                                    &policy, sizeof policy))
        reason = "Windows GS: CETシャドウスタックの設定を取得できません。";
    else if (policy.EnableUserShadowStack)
        reason = "Windows GS: CETシャドウスタック有効時のスタック切替は未対応です。";
    if (reason) {
        orre_xd_startup_diagnostic(reason);
        fprintf(stderr, "%s\n", reason);
        abort();
    }
    unsigned char *base = orre_guest_pointer(current->window, thread->stack, GS_STACK_SIZE);
    if (!base || ((uintptr_t)base & 15)) abort();
    orre_gs_context_init(&thread->context, base, base + GS_STACK_SIZE, run_entry, thread);
#else
    enum { GS_CONTEXT_WORDS = 20 };
    uintptr_t *registers = orre_guest_pointer(current->window,
        thread->stack + GS_STACK_SIZE - GS_CONTEXT_WORDS * sizeof(uintptr_t), GS_CONTEXT_WORDS * sizeof(uintptr_t));
    if (!registers) abort();
    memset(registers, 0, GS_CONTEXT_WORDS * sizeof *registers);
    registers[0] = (uintptr_t)run_entry;  // x19
    registers[1] = (uintptr_t)thread;     // x20
    registers[11] = (uintptr_t)orre_gs_context_start; // x30
    thread->context.stack_pointer = registers;
#endif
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
    if (!thread->context.stack_pointer) {
        prepare_context(current, thread);
        thread->native_owner = &native_thread_identity;
    } else if (thread->native_owner != &native_thread_identity) {
        abort();
    }
    XdGsThread *previous = threads->running;
    threads->running = thread;
    thread->executing = 1;
    ++current->dependents;
    orre_gs_swap(&thread->scheduler, &thread->context);
    --current->dependents;
    thread->executing = 0;
    threads->running = previous;
}

void PortGSthread_SwitchToScheduler(void) {
    XdGsThreads *threads = runtime()->xd_gs_threads;
    if (threads && threads->running) {
        XdGsThread *thread = threads->running;
        orre_gs_swap(&thread->context, &thread->scheduler);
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
        if (thread->guest && thread->context.stack_pointer && !thread->ended && thread->entry == entry) return 1;
    }
    return 0;
}

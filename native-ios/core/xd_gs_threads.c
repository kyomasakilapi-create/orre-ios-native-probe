#include "runtime_core.h"
#include "function_dispatch.h"
#include "xd_gs_threads.h"
#if !defined(ORRE_GC6E01_GS_THREADS)
#include "xd_rel.h"
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__APPLE__)
#include <dlfcn.h>
#endif

#if defined(ORRE_GC6E01_GS_THREADS)
enum { GS_THREADS = 256 };
#else
enum { GS_THREADS = 20 };
#endif
enum { GS_STACK_SIZE = 512 * 1024, GS_CONTEXT_WORDS = 20 };

typedef struct {
    void *stack_pointer;
    void *scheduler_stack_pointer;
    uint32_t guest, stack, entry, exit;
    uint32_t arguments[8];
    int ended, executing;
    const int *native_owner;
    const void *creator;
#if defined(ORRE_GC6E01_GS_THREADS)
    uint32_t gc6_context, gc6_resume;
#endif
} XdGsThread;

typedef struct {
    XdGsThread slots[GS_THREADS];
    XdGsThread *running;
#if defined(ORRE_GC6E01_GS_THREADS)
    uint32_t gc6_resume_sequence;
#endif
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

static _Noreturn void word_call_failed(OrreRuntime *current, uint32_t entry, const char *route,
                                       const void *caller, const char *signature, const char *reason) {
    const XdGsThreads *threads = current ? current->xd_gs_threads : NULL;
    const XdGsThread *thread = threads ? threads->running : NULL;
    const char *caller_name = "不明";
    unsigned long long caller_offset = 0;
#if defined(__APPLE__)
    Dl_info image = {0};
    if (caller && dladdr(caller, &image) && image.dli_fbase) {
        if (image.dli_sname) caller_name = image.dli_sname;
        caller_offset = (uintptr_t)caller - (uintptr_t)image.dli_fbase;
    }
#else
    (void)caller;
#endif
    char message[640];
    snprintf(message, sizeof message,
             "原作呼出し失敗｜%s｜要求=%08x %.96s｜呼出し元 %.96s (+0x%llx)｜スレッド=%08x｜ABI=%.12s｜%s",
             route, entry, colo_fn_name(entry), caller_name, caller_offset, thread ? thread->guest : 0,
             signature && *signature ? signature : "なし", reason);
    orre_xd_startup_call_failure(message);
    fprintf(stderr, "%s\n", message);
    abort();
}

static int integer_word(char type) {
    return type && strchr("ibcCsS", type);
}

static uint32_t normalize_word(char type, uint32_t word) {
    switch (type) {
    case 'b': return word & 1;
    case 'c': return word & UINT32_C(0xff);
    case 'C': return ((word & UINT32_C(0xff)) ^ UINT32_C(0x80)) - UINT32_C(0x80);
    case 's': return word & UINT32_C(0xffff);
    case 'S': return ((word & UINT32_C(0xffff)) ^ UINT32_C(0x8000)) - UINT32_C(0x8000);
    default: return word;
    }
}

uint32_t orre_game_call_words(uint32_t entry, const uint32_t *words, const char *route,
                             const void *caller, int require_void) {
    OrreRuntime *current = orre_runtime_current();
    if (!current) word_call_failed(current, entry, route, caller, NULL, "原作ランタイム未初期化");
    const OrreDispatchState *dispatch = orre_dispatch_current();
    if (!dispatch) word_call_failed(current, entry, route, caller, NULL, "関数表未初期化");
    OrreNativeFunction function = orre_dispatch_lookup(dispatch, entry);
    if (!function) {
        const char *reason = "関数表に要求先がありません";
#if !defined(ORRE_GC6E01_GS_THREADS)
        if (orre_rel_has_code(current, entry)) reason = "リンク済みRELのコードです。この呼出し口に対応する実体がありません";
#endif
        word_call_failed(current, entry, route, caller, NULL, reason);
    }
    const char *signature = orre_dispatch_word_signature(entry);
    if (!signature || !*signature)
        word_call_failed(current, entry, route, caller, signature, "登録済みの関数にワード呼出しABIがありません");
    if (require_void && strcmp(signature, "v"))
        word_call_failed(current, entry, route, caller, signature, "引数なし・戻り値なしのABIが必要です");
    if (*signature != 'v' && *signature != 'p' && !integer_word(*signature))
        word_call_failed(current, entry, route, caller, signature, "ワード呼出しABIの戻り値の型が不正です");
    uintptr_t arguments[8] = {0};
    for (size_t i = 0; signature[i + 1]; ++i) {
        if (i >= 8) word_call_failed(current, entry, route, caller, signature, "ワード呼出しABIの引数が8個を超えています");
        char type = signature[i + 1];
        if (type == 'p') {
            // 原作の引数はゲストアドレス。コードの論理IDも同じ規則で渡せる。
            if (words[i]) arguments[i] = (uintptr_t)current->window->reservation + words[i];
        } else if (integer_word(type)) {
            arguments[i] = normalize_word(type, words[i]);
        } else {
            word_call_failed(current, entry, route, caller, signature, "ワード呼出しABIの引数の型が不正です");
        }
    }
    uintptr_t result = orre_gs_call_words(function, arguments);
    if (*signature == 'v') return 0;
    if (*signature == 'p') {
        uint32_t address;
        if (!orre_guest_logical(current->window, (const void *)result, &address))
            word_call_failed(current, entry, route, caller, signature, "戻り値をゲストポインターへ変換できません");
        return address;
    }
    return normalize_word(*signature, (uint32_t)result);
}

static void run_entry(XdGsThread *thread) {
    const uint32_t result = orre_game_call_words(thread->entry, thread->arguments, "GS協調スレッド開始", thread->creator, 0);
    thread->ended = 1;
    if (thread->exit) {
        const uint32_t args[8] = {result};
        (void)orre_game_call_words(thread->exit, args, "GS協調スレッド終了", thread->creator, 0);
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
    *thread = (XdGsThread){.guest=address, .stack=stack, .entry=guest_word(current, entry), .exit=guest_word(current, exit),
        .creator=__builtin_extract_return_addr(__builtin_return_address(0))};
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

#if defined(ORRE_GC6E01_GS_THREADS)
enum { GC6_GS_ACTIVE_THREAD = 0x8047ac00, GC6_GS_ACTIVE_CONTEXT = 0x8047ac20,
       GC6_GS_ARGS = 0x0c, GC6_GS_ENTRY = 0x80, GC6_GS_EXIT = 0x84 };

void orre_gc6e01_gapp_dispatch(const void *callback, uint32_t id, const void *parameter) {
    OrreRuntime *current = runtime();
    const uint32_t entry = guest_word(current, callback);
    const char *abi = orre_dispatch_word_signature(entry);
    const char *route = "GC6E01 GSgapp";
    const void *caller = __builtin_extract_return_addr(__builtin_return_address(0));
    if (!abi || (strcmp(abi, "v") && strcmp(abi, "vi") && strcmp(abi, "vii") && strcmp(abi, "vip")))
        word_call_failed(current, entry, route, caller, abi, "GSgappの関数表またはABIが一致しません");
    const uint32_t words[8] = {id, guest_word(current, parameter)};
    (void)orre_game_call_words(entry, words, route, caller, 0);
}

void colo_gsthread_execute(void) {
    OrreRuntime *current = runtime();
    OrreGuestWindow *window = current->window;
    const uint32_t object = orre_read_be32(orre_guest_mem1(window, GC6_GS_ACTIVE_THREAD, 4));
    const uint32_t context = orre_read_be32(orre_guest_mem1(window, GC6_GS_ACTIVE_CONTEXT, 4));
    const unsigned char *regs = orre_guest_pointer(window, context, GC6_GS_EXIT + 4);
    if (!object || !regs) abort();
    const uint32_t entry = orre_read_be32(regs + GC6_GS_ENTRY);
    XdGsThread *thread = find(current->xd_gs_threads, object);
    if (!thread || thread->ended || thread->gc6_context != context || thread->gc6_resume != entry) {
        const uint32_t exit = orre_read_be32(regs + GC6_GS_EXIT);
        PortGSthread_Create((void *)(uintptr_t)object, (void *)(uintptr_t)entry, (void *)(uintptr_t)exit, GS_STACK_SIZE);
        thread = find(current->xd_gs_threads, object);
        thread->gc6_context = context;
        for (unsigned arg = 0; arg < sizeof thread->arguments / sizeof thread->arguments[0]; ++arg)
            thread->arguments[arg] = orre_read_be32(regs + GC6_GS_ARGS + 4 * arg);
    }
    PortGSthread_Run((void *)(uintptr_t)object);
}

void colo_gsthread_switch(void) {
    OrreRuntime *current = runtime();
    XdGsThreads *threads = current->xd_gs_threads;
    XdGsThread *thread = threads ? threads->running : NULL;
    if (!thread || thread->native_owner != &native_thread_identity) return;
    unsigned char *regs = orre_guest_pointer(current->window, thread->gc6_context, GC6_GS_EXIT + 4);
    if (!regs) abort();
    // The fixed scheduler treats the saved entry as opaque until it resumes.
    // Use a guest word that cannot be mistaken for a static DOL entry address.
    thread->gc6_resume = UINT32_C(0xc0000000) | (++threads->gc6_resume_sequence & UINT32_C(0x0fffffff));
    orre_write_be32(regs + GC6_GS_ENTRY, thread->gc6_resume);
    PortGSthread_SwitchToScheduler();
}
#endif

#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#elif defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include "colosseum_boot_session.h"
#include "colosseum_boot_abi.h"
#include "colosseum_draw_done.h"
#include "colosseum_exception.h"
#include "guest_stack.h"
#include "os_context.h"
#include "xd_fifo_sdk.h"
#include <stdio.h>
#include <string.h>
#if defined(__APPLE__) || defined(__linux__)
#include <dlfcn.h>
#endif

extern const OrreFunctionEntry orre_colosseum_functions[];
extern const size_t orre_colosseum_function_count;

/* 固定版のGXData内にあるGXInit用FIFO記述子。 */
#define GC6E01_GX_INIT_FIFO UINT32_C(0x803fcd58)
enum { GC6E01_GX_FIFO_SIZE = 0x80 };

static void report_missing_function(uint32_t address, const void *caller) {
    unsigned long long offset = 0;
#if defined(__APPLE__) || defined(__linux__)
    Dl_info image = {0};
    if (caller && dladdr(caller, &image) && image.dli_fbase &&
        (uintptr_t)caller >= (uintptr_t)image.dli_fbase)
        offset = (uintptr_t)caller - (uintptr_t)image.dli_fbase;
#else
    (void)caller;
#endif
    char message[160];
    snprintf(message, sizeof message, "GC6E01 関数表が間接呼出しを拒否しました。要求=%08x 呼出し元=+0x%llx",
             address, offset);
    OrreRuntime *runtime = orre_runtime_current();
    if (runtime && runtime->xd_startup_call_failure) orre_xd_startup_call_failure(message);
    else orre_xd_startup_diagnostic(message);
}

static int checked_storage(OrreGuestWindow *window, void *pointer, size_t size, uint32_t *address) {
    if (!pointer || !orre_guest_checked(window, pointer, size, address)) return 0;
    if (*address >= ORRE_MEM1_UNCACHED_BASE && *address - ORRE_MEM1_UNCACHED_BASE < ORRE_MAIN_SIZE)
        *address = ORRE_MEM1_BASE + (*address - ORRE_MEM1_UNCACHED_BASE);
    return 1;
}

static int overlaps(uint32_t first, size_t first_size, uint32_t second, size_t second_size) {
    return (uint64_t)first < (uint64_t)second + second_size && (uint64_t)second < (uint64_t)first + first_size;
}

int orre_gc6e01_boot_session_unbind(OrreGc6e01BootSession *session) {
    if (!session) return 0;
    OrreRuntime *runtime = session->runtime;
    if (!runtime) return 1;
    OrreDispatchState *dispatch = session->dispatch;
    if (runtime != orre_runtime_current() || runtime->polling ||
        (dispatch && (dispatch != orre_xd_fifo_sdk_game_dispatch() || dispatch != orre_dispatch_current())) ||
        (session->rel.dispatch && orre_gc6e01_rel_runtime_current() != &session->rel)) return 0;

    if (session->video) {
        if (!orre_video_shutdown(session->video)) return 0;
        session->video = NULL;
    }
    if (session->dvd.runtime && !orre_dvd_shutdown(&session->dvd)) return 0;
    if (session->draw_done_bound) {
        if (!orre_gc6e01_draw_done_unbind(runtime)) return 0;
        session->draw_done_bound = 0;
    }
    if (session->rel.dispatch && !orre_gc6e01_rel_runtime_unbind(&session->rel)) return 0;
    orre_gc6e01_clear_exception_handler(runtime);
    const int reports_failures = dispatch && dispatch->failed_lookup == report_missing_function;
    if (reports_failures) dispatch->failed_lookup = NULL;
    if (!orre_xd_fifo_sdk_unbind()) {
        if (reports_failures) dispatch->failed_lookup = report_missing_function;
        return 0;
    }
    *session = (OrreGc6e01BootSession){0};
    return 1;
}

static int bind_prepared(OrreGc6e01BootSession *session, OrreRuntime *runtime, OrreXdFifo *fifo,
                         OrreDiscReader *reader, const OrreDiscDolMap *dol, const OrreExtraState *extra,
                         uint32_t bss_size, const OrreGc6e01BootVideo *video, void *draw_interrupt_context,
                         const OrreFunctionEntry *functions, size_t function_count) {
    uint32_t queue, video_irq, draw_irq;
    if (!session || session->runtime || !orre_gc6e01_arena_ready(runtime) || runtime->polling ||
        orre_xd_fifo_window(fifo) != runtime->window || !dol || !dol->count || !functions || !function_count ||
        dol->count > ORRE_DISC_DOL_REGION_LIMIT || !extra || extra->phase != 1 || !video ||
        !checked_storage(runtime->window, video->queue, 8, &queue) ||
        !checked_storage(runtime->window, video->interrupt_context, ORRE_CONTEXT_SIZE, &video_irq) ||
        !checked_storage(runtime->window, draw_interrupt_context, ORRE_CONTEXT_SIZE, &draw_irq) ||
        overlaps(queue, 8, video_irq, ORRE_CONTEXT_SIZE) || overlaps(queue, 8, draw_irq, ORRE_CONTEXT_SIZE) ||
        overlaps(video_irq, ORRE_CONTEXT_SIZE, draw_irq, ORRE_CONTEXT_SIZE)) return 0;

    /* DOLローダーはBSSがある場合、最後の領域としてその範囲を返す。 */
    const OrreDiscDolRegion *bss = &dol->regions[dol->count - 1];
    if (!bss_size || bss->size != bss_size || bss->address > GC6E01_GX_INIT_FIFO ||
        !orre_guest_mem1(runtime->window, bss->address, bss->size) ||
        (uint64_t)GC6E01_GX_INIT_FIFO + GC6E01_GX_FIFO_SIZE > (uint64_t)bss->address + bss->size) return 0;
    void *object = orre_guest_mem1(runtime->window, GC6E01_GX_INIT_FIFO, GC6E01_GX_FIFO_SIZE);
    if (!object || !orre_xd_fifo_sdk_bind_game(fifo, object, functions, function_count, extra)) return 0;

    session->runtime = runtime;
    session->dispatch = orre_xd_fifo_sdk_game_dispatch();
    if (session->dispatch &&
        orre_gc6e01_rel_runtime_bind(&session->rel, session->dispatch, orre_gc6e01_rel_modules,
                                    orre_gc6e01_rel_module_count, dol) &&
        orre_dvd_bind(&session->dvd, runtime, session->dispatch, reader) &&
        orre_gc6e01_draw_done_bind(runtime, session->dispatch, draw_interrupt_context)) {
        session->draw_done_bound = 1;
        session->video = orre_video_bind(runtime, session->dispatch, video->queue, video->interrupt_context,
                                         video->dtv, video->present, video->present_context, NULL, 0);
        if (session->video) {
            if (runtime->xd_diagnostic_mode && runtime->xd_startup_diagnostic)
                session->dispatch->failed_lookup = report_missing_function;
            return 1;
        }
    }

    orre_gc6e01_boot_session_unbind(session);
    return 0;
}

int orre_gc6e01_boot_session_bind_with_functions(
    OrreGc6e01BootSession *session, OrreRuntime *runtime, OrreXdFifo *fifo, OrreDiscReader *reader,
    const OrreDiscDolMap *dol, const OrreExtraState *extra, const OrreGc6e01BootVideo *video,
    void *draw_interrupt_context, const OrreFunctionEntry *functions, size_t function_count) {
    OrreDiscRevision revision;
    OrreDiscLayout layout;
    if (!session || session->runtime || !reader ||
        !orre_disc_reader_revision(reader, &revision) || !orre_disc_revision_is_pinned_colosseum(&revision) ||
        !orre_disc_reader_inspect(reader, &layout)) return 0;
    return bind_prepared(session, runtime, fifo, reader, dol, extra, layout.bss_size, video, draw_interrupt_context,
                         functions, function_count);
}

int orre_gc6e01_boot_session_bind(OrreGc6e01BootSession *session, OrreRuntime *runtime, OrreXdFifo *fifo,
                                  OrreDiscReader *reader, const OrreDiscDolMap *dol, const OrreExtraState *extra,
                                  const OrreGc6e01BootVideo *video, void *draw_interrupt_context) {
    return orre_gc6e01_boot_session_bind_with_functions(session, runtime, fifo, reader, dol, extra, video,
        draw_interrupt_context, orre_colosseum_functions, orre_colosseum_function_count);
}

typedef struct {
    OrreExtraState *extra;
    int32_t (*entry)(int32_t, void *);
    int32_t exit_code;
    char *error;
    size_t capacity;
} Gc6e01Entry;

static void *call_gc6e01_entry(void *context) {
    Gc6e01Entry *boot = context;
    orre_gc6e01_boot_trace("ゲストスタックへ切替済み。追加領域を初期化");
    if (!orre_extra_initialize(boot->extra, boot->error, boot->capacity)) return NULL;
    orre_gc6e01_boot_trace("追加領域の初期化完了。通常の原作入口記録を保存");
    orre_xd_startup_diagnostic("GC6E01 ARM64原作入口 800055E0 を呼出し。");
    orre_gc6e01_boot_trace("ARM64原作入口 800055E0 を呼出し");
    boot->exit_code = boot->entry(0, NULL);
    orre_xd_startup_diagnostic("GC6E01 ARM64原作入口から復帰。");
    return boot;
}

int orre_gc6e01_boot_session_call(OrreGc6e01BootSession *session, OrreThreads *threads, OrreExtraState *extra,
                                  int32_t *exit_code, char *error, size_t capacity) {
    const uint32_t entry = UINT32_C(0x800055e0); // Transformed C entry after the disc's PPC loader entry.
    OrreRuntime *runtime = orre_runtime_current();
    if (!session || !runtime || session->runtime != runtime || !runtime->initialized || runtime->polling ||
        !session->dispatch || session->dispatch != orre_dispatch_current() || !session->video || !session->draw_done_bound ||
        !orre_threads_has_execution(threads) || !extra || extra != session->dispatch->extra || extra->phase != 1 || !exit_code) {
        snprintf(error, capacity, "GC6E01 起動セッションまたはゲスト所有者が未準備です。");
        return 0;
    }
    const char *abi = orre_dispatch_word_signature(entry);
    OrreNativeFunction native = orre_dispatch_lookup(session->dispatch, entry);
    if (!native || !abi || strcmp(abi, "iip")) {
        snprintf(error, capacity, "GC6E01 ARM64原作入口の関数表または型が一致しません。");
        return 0;
    }
    Gc6e01Entry boot = {extra, (int32_t (*)(int32_t, void *))native, 0, error, capacity};
    void *returned = NULL;
    orre_gc6e01_boot_trace("ゲストスタックの切替を開始");
    if (!orre_guest_stack_call(runtime->window, call_gc6e01_entry, &boot, &returned, error, capacity) ||
        returned != &boot) return 0;
    *exit_code = boot.exit_code;
    return 1;
}

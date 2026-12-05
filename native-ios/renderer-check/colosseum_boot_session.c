#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#elif defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#include "colosseum_boot_session.h"
#include "colosseum_boot_abi.h"
#include "colosseum_draw_done.h"
#include "os_context.h"
#include "xd_fifo_sdk.h"
#include <stdio.h>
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
    orre_xd_startup_diagnostic(message);
}

int orre_gc6e01_boot_session_unbind(OrreGc6e01BootSession *session) {
    if (!session) return 0;
    OrreRuntime *runtime = session->runtime;
    if (!runtime) return 1;
    OrreDispatchState *dispatch = session->dispatch;
    if (runtime != orre_runtime_current() || runtime->polling ||
        (dispatch && (dispatch != orre_xd_fifo_sdk_game_dispatch() || dispatch != orre_dispatch_current())) ||
        (session->rel.dispatch && orre_gc6e01_rel_runtime_current() != &session->rel)) return 0;

    if (session->dvd.runtime && !orre_dvd_shutdown(&session->dvd)) return 0;
    if (session->draw_done_bound) {
        if (!orre_gc6e01_draw_done_unbind(runtime)) return 0;
        session->draw_done_bound = 0;
    }
    if (session->rel.dispatch && !orre_gc6e01_rel_runtime_unbind(&session->rel)) return 0;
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
                         uint32_t bss_size, void *draw_interrupt_context) {
    if (!session || session->runtime || !orre_gc6e01_arena_ready(runtime) || runtime->polling ||
        orre_xd_fifo_window(fifo) != runtime->window || !dol || !dol->count ||
        dol->count > ORRE_DISC_DOL_REGION_LIMIT || !extra || extra->phase != 1 ||
        !draw_interrupt_context ||
        !orre_guest_checked(runtime->window, draw_interrupt_context, ORRE_CONTEXT_SIZE, NULL)) return 0;

    /* DOLローダーはBSSがある場合、最後の領域としてその範囲を返す。 */
    const OrreDiscDolRegion *bss = &dol->regions[dol->count - 1];
    if (!bss_size || bss->size != bss_size || bss->address > GC6E01_GX_INIT_FIFO ||
        !orre_guest_mem1(runtime->window, bss->address, bss->size) ||
        (uint64_t)GC6E01_GX_INIT_FIFO + GC6E01_GX_FIFO_SIZE > (uint64_t)bss->address + bss->size) return 0;
    void *object = orre_guest_mem1(runtime->window, GC6E01_GX_INIT_FIFO, GC6E01_GX_FIFO_SIZE);
    if (!object || !orre_xd_fifo_sdk_bind_game(fifo, object, orre_colosseum_functions,
                                              orre_colosseum_function_count, extra)) return 0;

    session->runtime = runtime;
    session->dispatch = orre_xd_fifo_sdk_game_dispatch();
    if (session->dispatch &&
        orre_gc6e01_rel_runtime_bind(&session->rel, session->dispatch, orre_gc6e01_rel_modules,
                                    orre_gc6e01_rel_module_count, dol) &&
        orre_dvd_bind(&session->dvd, runtime, session->dispatch, reader) &&
        orre_gc6e01_draw_done_bind(runtime, session->dispatch, draw_interrupt_context)) {
        session->draw_done_bound = 1;
        if (runtime->xd_diagnostic_mode && runtime->xd_startup_diagnostic)
            session->dispatch->failed_lookup = report_missing_function;
        return 1;
    }

    orre_gc6e01_boot_session_unbind(session);
    return 0;
}

int orre_gc6e01_boot_session_bind(OrreGc6e01BootSession *session, OrreRuntime *runtime, OrreXdFifo *fifo,
                                  OrreDiscReader *reader, const OrreDiscDolMap *dol, const OrreExtraState *extra,
                                  void *draw_interrupt_context) {
    OrreDiscRevision revision;
    OrreDiscLayout layout;
    if (!session || session->runtime || !reader ||
        !orre_disc_reader_revision(reader, &revision) || !orre_disc_revision_is_pinned_colosseum(&revision) ||
        !orre_disc_reader_inspect(reader, &layout)) return 0;
    return bind_prepared(session, runtime, fifo, reader, dol, extra, layout.bss_size, draw_interrupt_context);
}

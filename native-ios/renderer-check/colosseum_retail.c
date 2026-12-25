#include "colosseum_retail.h"
#include "colosseum_boot_abi.h"
#include "colosseum_boot_session.h"
#include "guest_bridge.h"
#include <stdio.h>
#include <stdlib.h>

extern const OrreFunctionEntry orre_colosseum_functions[];
extern const size_t orre_colosseum_function_count;
extern const OrreExtraImage orre_compiled_extra;

static int failure(char *error, size_t capacity, const char *message) {
    if (error && capacity) snprintf(error, capacity, "%s", message);
    return 0;
}

int orre_gc6e01_retail_enter(OrreRuntime *runtime, OrreDiscReader *reader, const OrreDiscDolMap *dol,
                             const OrreGc6e01RetailHost *host, int32_t *exit_code, char *error, size_t capacity) {
    if (!orre_gc6e01_arena_ready(runtime) || runtime->initialized || !reader || !dol || !host ||
        !host->start_renderer || !host->stop_renderer || !host->present || !host->stage || !host->pad || !exit_code)
        return failure(error, capacity, "GC6E01 起動セッションの入力が不正です。");
    if (!error) capacity = 0;

    OrreGuestWindow *window = runtime->window;
    OrreExtraState extra = {0};
    OrreGc6e01BootSession session = {0};
    OrreXdFifo *fifo = NULL;
    OrreThreads *threads = NULL;
    int owns_memory = 0, renderer = 0, execution_check = 0, called = 0;

    runtime->xd_diagnostic_mode = 1;
    runtime->xd_startup_diagnostic = host->stage;
    runtime->xd_startup_call_failure = host->call_failure ? host->call_failure : host->stage;
    runtime->xd_startup_context = host->context;

    const uint32_t address = orre_guest_low_alloc(window, 0x1000);
    unsigned char *support = orre_guest_pointer(window, address, 0x1000);
    if (!address || !support || !orre_pad_bind(runtime, host->pad)) {
        failure(error, capacity, "GC6E01 OS文脈またはゲーム入力を準備できません。");
        goto release;
    }
    orre_gc6e01_boot_trace("追加領域を読み込み");
    if (!orre_extra_load(window, &orre_compiled_extra, &extra, error, capacity)) goto release;

    orre_gc6e01_boot_trace("Metalとゲストメモリーの接続を開始");
    owns_memory = orre_renderer_memory_acquire(window);
    renderer = owns_memory && host->start_renderer(host->context);
    if (!renderer) {
        failure(error, capacity, "GC6E01 Metalまたはゲストメモリーの接続に失敗しました。");
        goto release;
    }
    orre_gc6e01_boot_trace("Metal接続済み。FIFOと起動セッションを設定");
    fifo = orre_xd_fifo_open(runtime);
    const OrreGc6e01BootVideo video = {support + 0x800, support + 0x820, 0, host->present, host->context};
    if (!fifo || !orre_gc6e01_boot_session_bind_with_functions(&session, runtime, fifo, reader, dol, &extra,
            &video, support + 0xb00, orre_colosseum_functions, orre_colosseum_function_count)) {
        failure(error, capacity, "GC6E01 関数表、REL、DVD、またはVIの登録に失敗しました。");
        goto release;
    }
    orre_gc6e01_boot_trace("ARM64関数表・REL・DVD・VI登録完了");
    host->stage(host->context, "GC6E01 ARM64関数表・REL・DVD・VI 登録完了。");

    threads = orre_threads_bind(runtime, session.dispatch, support, support + 0x400, error, capacity);
    if (!threads) goto release;
    execution_check = orre_renderer_memory_set_execution_check(orre_threads_has_execution, threads);
    if (!execution_check) {
        failure(error, capacity, "GC6E01 描画をゲストスレッドに接続できません。");
        goto release;
    }
    OSInit();
    called = orre_gc6e01_boot_session_call(&session, threads, &extra, exit_code, error, capacity);

release:
    if (execution_check && !orre_renderer_memory_set_execution_check(NULL, NULL)) abort();
    if (threads && !orre_threads_shutdown(threads, NULL, 0)) abort();
    if (!orre_gc6e01_boot_session_unbind(&session)) abort();
    if (fifo && !orre_xd_fifo_close(fifo)) abort();
    if (renderer) host->stop_renderer(host->context);
    if (owns_memory && !orre_renderer_memory_release()) abort();
    if (!orre_runtime_clear_events(runtime)) abort();
    runtime->xd_startup_diagnostic = NULL;
    runtime->xd_startup_call_failure = NULL;
    runtime->xd_startup_context = NULL;
    return called;
}

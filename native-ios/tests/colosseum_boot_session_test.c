/* ディスク版照合で合成ISOを拒否したあと、照合後の同じ処理を直接検査する。 */
#include "../renderer-check/colosseum_boot_session.c"
#include "xd_console_control.h"
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { fprintf(stderr, "GC6E01起動セッション %d: %s\n", __LINE__, #condition); return 1; } \
} while (0)

static unsigned calls;
static void completed(void) { ++calls; }
static void *error_context;
static uint32_t error_number, error_status, error_address;
static void handle_error(uint32_t error, void *context, ...) {
    va_list arguments;
    va_start(arguments, context);
    error_status = va_arg(arguments, uint32_t);
    error_address = va_arg(arguments, uint32_t);
    va_end(arguments);
    error_number = error;
    error_context = context;
}

const OrreFunctionEntry orre_colosseum_functions[] = {
    {0x80003100, completed, "synthetic", "", "v"},
    {0x80006378, (OrreNativeFunction)handle_error, "synthetic variadic error handler", NULL, NULL},
};
const size_t orre_colosseum_function_count = sizeof(orre_colosseum_functions) / sizeof(orre_colosseum_functions[0]);
void OSSetErrorHandler(uint32_t error, const void *handler);
static const OrreGc6e01RelSection sections[] = {{0, 0}, {0x41, 0x20}, {0, 0x20}};
const OrreGc6e01RelLayout orre_gc6e01_rel_layouts[] = {
    {1, 0x81c00000, 0x60, 0x81c00080, 0x20, sections, 3, {0x81c00040, 0x81c00044, 0x81c00048}, {0}}
};
const size_t orre_gc6e01_rel_layout_count = 1;
const OrreGc6e01RelModule orre_gc6e01_rel_modules[] = {
    {orre_gc6e01_rel_layouts, {
        {0x81c00040, completed, "synthetic prolog", "", "v"},
        {0x81c00044, completed, "synthetic epilog", "", "v"},
        {0x81c00048, completed, "synthetic unresolved", "", "v"},
    }}
};
const size_t orre_gc6e01_rel_module_count = 1;

/* Metalを使わず、FIFO SDKが受け取った記述子と実際の関数表の所有権を確認する。 */
struct OrreXdFifo { OrreGuestWindow *window; };
static OrreDispatchState sdk;
static void *init_fifo;
static OrreRuntime *draw_runtime;
static int reject_draw_bind, reject_sdk_unbind;
OrreGuestWindow *orre_xd_fifo_window(OrreXdFifo *fifo) { return fifo ? fifo->window : NULL; }
OrreDispatchState *orre_xd_fifo_sdk_game_dispatch(void) { return init_fifo ? &sdk : NULL; }
int orre_xd_fifo_sdk_bind_game(OrreXdFifo *fifo, void *object, const OrreFunctionEntry *functions,
                              size_t count, const OrreExtraState *extra) {
    if (init_fifo || !orre_dispatch_bind(&sdk, fifo->window, functions, count, extra) ||
        !orre_dispatch_claim_current(&sdk)) return 0;
    init_fifo = object;
    return 1;
}
int orre_xd_fifo_sdk_unbind(void) {
    if (reject_sdk_unbind || !init_fifo || draw_runtime || sdk.linked_context ||
        !orre_dispatch_release_current(&sdk)) return 0;
    init_fifo = NULL;
    return 1;
}
int orre_gc6e01_draw_done_bind(OrreRuntime *runtime, const OrreDispatchState *dispatch, void *context) {
    if (reject_draw_bind || draw_runtime || dispatch != orre_dispatch_current() ||
        !orre_guest_checked(runtime->window, context, ORRE_CONTEXT_SIZE, NULL)) return 0;
    draw_runtime = runtime;
    return 1;
}
int orre_gc6e01_draw_done_unbind(OrreRuntime *runtime) {
    if (draw_runtime != runtime || orre_dispatch_current() != &sdk) return 0;
    draw_runtime = NULL;
    return 1;
}

uint32_t ARGetBaseAddress(void) { return 0; }
void ARInit(void *allocation_stack, uint32_t stack_count) { (void)allocation_stack; (void)stack_count; }
void orre_host_wait_ns(void *context, uint64_t ns) { (void)context; (void)ns; }
static uint64_t clock_ns(void *context) { (void)context; return 0; }
static unsigned diagnostics;
static void report(void *context, const char *message) {
    if (context != &diagnostics) _Exit(74);
    ++diagnostics;
    fprintf(stderr, "%s\n", message);
    fflush(stderr);
}
static void expect_abort(int signal_number) { _Exit(signal_number == SIGABRT ? 73 : 74); }

static unsigned char iso[0x10000];
static int read_at(void *context, uint64_t offset, void *target, size_t size) {
    if (offset > sizeof(iso) || size > sizeof(iso) - offset) return 0;
    memcpy(target, (const unsigned char *)context + offset, size);
    return 1;
}
static void make_disc(void) {
    memcpy(iso, "GC6E01", 6);
    orre_write_be32(iso + 0x1c, 0xc2339f3d);
    orre_write_be32(iso + 0x420, 0x1000);
    orre_write_be32(iso + 0x424, 0x3000);
    orre_write_be32(iso + 0x428, 0x1c);
    orre_write_be32(iso + 0x1000, 0x100);
    orre_write_be32(iso + 0x1048, 0x80003100);
    orre_write_be32(iso + 0x1090, 0x20);
    orre_write_be32(iso + 0x10d8, 0x803fc000);
    orre_write_be32(iso + 0x10dc, 0x1000);
    orre_write_be32(iso + 0x10e0, 0x80003100);
    orre_write_be32(iso + 0x3000, 0x01000000);
    orre_write_be32(iso + 0x3008, 2);
    orre_write_be32(iso + 0x3010, 0x4000);
    orre_write_be32(iso + 0x3014, 4);
    memcpy(iso + 0x3018, "abc", 4);
    memcpy(iso + 0x4000, "test", 4);
}

int main(int argc, char **argv) {
    const int missing = argc == 2 && !strcmp(argv[1], "--missing-indirect");
    const int quiet = argc == 2 && !strcmp(argv[1], "--missing-indirect-quiet");
    const int wrong_handler = argc == 2 && !strcmp(argv[1], "--wrong-error-handler");
    CHECK(argc == 1 || missing || quiet || wrong_handler);
    make_disc();
    char error[256];
    OrreDiscReader *reader = orre_disc_reader_open(read_at, iso, sizeof(iso), error, sizeof(error));
    OrreGuestWindow window = {0};
    OrreRuntime runtime = {0};
    OrreDiscBoot boot;
    OrreDiscDolMap dol;
    OrreGc6e01BootSession session = {0};
    OrreExtraState extra = {0};
    const unsigned char extra_byte = 0;
    const OrreExtraImage extra_image = {ORRE_EXTRA_BASE, &extra_byte, 1, NULL, 0, NULL, 0};
    OrreXdFifo fifo = {&window};
    CHECK(reader && orre_guest_window_open(&window));
    CHECK(orre_disc_reader_load_mem1_with_map(reader, window.mem1, ORRE_MEM1_SIZE, &boot, &dol));
    CHECK(orre_runtime_bind(&runtime, &window, &boot, clock_ns, NULL));
    runtime.xd_diagnostic_mode = !quiet;
    runtime.xd_startup_diagnostic = report;
    runtime.xd_startup_context = &diagnostics;
    CHECK(orre_extra_load(&window, &extra_image, &extra, error, sizeof(error)));
    void *draw_context = orre_guest_mem1(&window, 0x80010500, ORRE_CONTEXT_SIZE);
    CHECK(!bind_prepared(&session, &runtime, &fifo, reader, &dol, &extra, 0x1000, draw_context));
    OSSetArenaHi(orre_guest_main(&window, 0x81c00000, 0));

    CHECK(!orre_gc6e01_boot_session_bind(&session, &runtime, &fifo, reader, &dol, &extra, draw_context));
    CHECK(!bind_prepared(&session, &runtime, &fifo, reader, &dol, &extra, 0xf00, draw_context));
    OrreDiscDolMap outside_bss = dol;
    outside_bss.regions[dol.count - 1].address = 0x803fb000;
    CHECK(!bind_prepared(&session, &runtime, &fifo, reader, &outside_bss, &extra, 0x1000, draw_context));
    CHECK(!bind_prepared(&session, &runtime, &fifo, NULL, &dol, &extra, 0x1000, draw_context));
    CHECK(!bind_prepared(&session, &runtime, &fifo, reader, &dol, &extra, 0x1000, NULL));
    reject_draw_bind = 1;
    CHECK(!bind_prepared(&session, &runtime, &fifo, reader, &dol, &extra, 0x1000, draw_context));
    reject_draw_bind = 0;
    CHECK(!session.runtime && !orre_dispatch_current() && !orre_gc6e01_rel_runtime_current() && !sdk.failed_lookup);
    CHECK(!DVDGetCurrentDiskID());

    CHECK(bind_prepared(&session, &runtime, &fifo, reader, &dol, &extra, 0x1000, draw_context));
    CHECK(init_fifo == orre_guest_mem1(&window, 0x803fcd58, 0x80));
    CHECK(session.dispatch == orre_dispatch_current() && session.dvd.dispatch == session.dispatch &&
          session.rel.dispatch == session.dispatch && orre_gc6e01_rel_runtime_current() == &session.rel &&
          session.draw_done_bound && draw_runtime == &runtime);
    CHECK(!session.dvd.initialized && !orre_dispatch_lookup(session.dispatch, 0x81c00040) &&
          orre_dispatch_lookup(session.dispatch, 0x80003100) == completed && !calls);
    CHECK(!!sdk.failed_lookup == !quiet && !diagnostics);
    if (missing || quiet) {
        CHECK(signal(SIGABRT, expect_abort) != SIG_ERR);
        (void)colo_fn((void *)(orre_guest_base + UINT32_C(0x81c00040)));
        return 1;
    }
    if (wrong_handler) {
        CHECK(signal(SIGABRT, expect_abort) != SIG_ERR);
        OSSetErrorHandler(15, orre_guest_mem1(&window, 0x80003100, 1));
        return 1;
    }
    CHECK(!orre_runtime_unbind(&runtime));
    CHECK(!bind_prepared(&session, &runtime, &fifo, reader, &dol, &extra, 0x1000, draw_context));
    CHECK(!orre_console_dispatch_error(&runtime, 15, draw_context, 0, 0));
    OSSetErrorHandler(15, orre_guest_mem1(&window, 0x80006378, 1));
    CHECK(orre_console_dispatch_error(&runtime, 15, draw_context, 0x01020304, 0x89abcdef));
    CHECK(error_number == 15 && error_context == draw_context &&
          error_status == 0x01020304 && error_address == 0x89abcdef);
    OSSetErrorHandler(15, NULL);
    CHECK(!orre_console_dispatch_error(&runtime, 15, draw_context, 0, 0));
    DVDInit();
    char *path = orre_guest_mem1(&window, 0x80010000, 4);
    void *info = orre_guest_mem1(&window, 0x80010100, 60);
    char *bytes = orre_guest_mem1(&window, 0x80010200, 4);
    memcpy(path, "abc", 4);
    CHECK(DVDOpen(path, info) && DVDReadAsyncPrio(info, bytes, 4, 0, NULL, 2));
    CHECK(runtime.pending == 1 && !memcmp(bytes, "test", 4));
    reject_sdk_unbind = 1;
    CHECK(!orre_gc6e01_boot_session_unbind(&session) && sdk.failed_lookup && orre_dispatch_current() == &sdk);
    reject_sdk_unbind = 0;
    CHECK(orre_gc6e01_boot_session_unbind(&session) && orre_gc6e01_boot_session_unbind(&session));
    CHECK(!runtime.pending && !session.runtime && !orre_dispatch_current() && !DVDGetCurrentDiskID() &&
          !draw_runtime && !sdk.failed_lookup && !diagnostics);
    CHECK(orre_read_be32((unsigned char *)info + 0xc) == 10);
    runtime.xd_diagnostic_mode = 0;
    CHECK(bind_prepared(&session, &runtime, &fifo, reader, &dol, &extra, 0x1000, draw_context));
    CHECK(!sdk.failed_lookup && orre_gc6e01_boot_session_unbind(&session) && orre_runtime_unbind(&runtime));
    orre_guest_window_close(&window);
    CHECK(!window.mem1);
    orre_disc_reader_close(reader);
    return 0;
}

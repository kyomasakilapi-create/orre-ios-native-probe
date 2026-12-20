/* ディスク版照合で合成ISOを拒否したあと、照合後の同じ処理を直接検査する。 */
#include "../renderer-check/colosseum_boot_session.c"
#include "xd_console_control.h"
#include "xd_pad.h"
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
static struct {
    unsigned pre, presented, post;
    void *interrupt_context;
    unsigned char *xfb;
} retrace;
static void pre_retrace(uint32_t count) {
    if (OSGetCurrentContext() != retrace.interrupt_context || count != ++retrace.pre ||
        retrace.presented + 1 != count || retrace.post + 1 != count) abort();
    if (count == 2) {
        VISetBlack(0);
        VIFlush();
    }
}
static void present_frame(void *context, const OrreVideoFrame *frame) {
    unsigned count = ++retrace.presented;
    if (context != &retrace || frame->retrace != count || retrace.pre != count ||
        retrace.post + 1 != count || frame->width != 16 || frame->height != 2 || frame->stride != 32 ||
        frame->xfb_guest != UINT32_C(0x80011100)) abort();
    if (count == 1 ? !frame->black || frame->yuyv || frame->size :
                     frame->black || frame->yuyv != retrace.xfb || frame->size != 64) abort();
}
static void post_retrace(uint32_t count) {
    if (OSGetCurrentContext() != retrace.interrupt_context || count != ++retrace.post ||
        retrace.presented != count) abort();
}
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
static void handle_xd_error(uint16_t error, void *context, uint32_t status, uint32_t address) {
    error_number = error;
    error_context = context;
    error_status = status;
    error_address = address;
}

static void handle_decrementer(uint32_t exception, void *context) {
    (void)exception;
    (void)context;
    abort();
}

static const uint32_t pad_address = UINT32_C(0x80011200);
int32_t PADInit(void);
uint32_t PADRead(void *status);

static void read_touch(void *context, OrrePadSample samples[ORRE_PAD_PORTS], int polling) {
    samples[0] = orre_touch_pad_sample(context, NULL, polling);
}
static void close_touch(void *context) { orre_touch_pad_close(context); }
OrrePadBackend orre_apple_pad_backend(void) { abort(); }

static int32_t synthetic_game_entry(int32_t argc, void *argv) {
    const OrreRuntime *runtime = orre_runtime_current();
    if (argc || argv || !runtime || !runtime->window->stack_in_use) abort();
    unsigned char *pad = orre_guest_mem1(runtime->window, pad_address, ORRE_PAD_PORTS * 12);
    if (!pad || !PADInit() || PADRead(pad) || pad[0] || pad[1] || pad[2] || pad[3]) abort();
    return 55;
}

const OrreFunctionEntry orre_colosseum_functions[] = {
    {0x80003100, completed, "synthetic", "", "v"},
    {0x80003104, (OrreNativeFunction)handle_xd_error, "synthetic fixed-argument handler", NULL, "vipii"},
    {0x800055e0, (OrreNativeFunction)synthetic_game_entry, "synthetic entry", NULL, "iip"},
    {0x80006378, (OrreNativeFunction)handle_error, "synthetic variadic error handler", NULL, NULL},
    {0x800064a0, (OrreNativeFunction)handle_decrementer, "synthetic decrementer handler", NULL, "vip"},
    {0x801bfd10, (OrreNativeFunction)post_retrace, "synthetic post retrace", NULL, "vi"},
    {0x801bff18, (OrreNativeFunction)pre_retrace, "synthetic pre retrace", NULL, "vi"},
};
const size_t orre_colosseum_function_count = sizeof(orre_colosseum_functions) / sizeof(orre_colosseum_functions[0]);
uint32_t OSSetErrorHandler(uint32_t error, uint32_t handler);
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
static uint64_t clock_ns(void *context) { return *(const uint64_t *)context; }
uint64_t orre_host_monotonic_ns(void *unused) { (void)unused; return UINT64_C(17000000); }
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
    uint64_t now = 0;
    CHECK(reader && orre_guest_window_open(&window));
    CHECK(orre_disc_reader_load_mem1_with_map(reader, window.mem1, ORRE_MEM1_SIZE, &boot, &dol));
    CHECK(orre_runtime_bind(&runtime, &window, &boot, clock_ns, &now));
    runtime.xd_frame.fps = 60;
    runtime.xd_diagnostic_mode = !quiet;
    runtime.xd_startup_diagnostic = report;
    runtime.xd_startup_context = &diagnostics;
    CHECK(orre_extra_load(&window, &extra_image, &extra, error, sizeof(error)));
    void *draw_context = orre_guest_mem1(&window, 0x80010500, ORRE_CONTEXT_SIZE);
    void *video_queue = orre_guest_mem1(&window, 0x80010800, 8);
    retrace.interrupt_context = orre_guest_mem1(&window, 0x80010900, ORRE_CONTEXT_SIZE);
    OrreGc6e01BootVideo video = {video_queue, retrace.interrupt_context, 0, present_frame, &retrace};
    CHECK(!bind_prepared(&session, &runtime, &fifo, reader, &dol, &extra, 0x1000, &video, draw_context,
                         orre_colosseum_functions, orre_colosseum_function_count));
    OSSetArenaHi(orre_guest_main(&window, 0x81c00000, 0));

    CHECK(!orre_gc6e01_boot_session_bind(&session, &runtime, &fifo, reader, &dol, &extra, &video, draw_context));
    CHECK(!bind_prepared(&session, &runtime, &fifo, reader, &dol, &extra, 0xf00, &video, draw_context,
                         orre_colosseum_functions, orre_colosseum_function_count));
    OrreDiscDolMap outside_bss = dol;
    outside_bss.regions[dol.count - 1].address = 0x803fb000;
    CHECK(!bind_prepared(&session, &runtime, &fifo, reader, &outside_bss, &extra, 0x1000, &video, draw_context,
                         orre_colosseum_functions, orre_colosseum_function_count));
    CHECK(!bind_prepared(&session, &runtime, &fifo, NULL, &dol, &extra, 0x1000, &video, draw_context,
                         orre_colosseum_functions, orre_colosseum_function_count));
    CHECK(!bind_prepared(&session, &runtime, &fifo, reader, &dol, &extra, 0x1000, &video, NULL,
                         orre_colosseum_functions, orre_colosseum_function_count));
    CHECK(!bind_prepared(&session, &runtime, &fifo, reader, &dol, &extra, 0x1000, &video, video_queue,
                         orre_colosseum_functions, orre_colosseum_function_count));
    if (window.mem1_uncached) {
        void *alias = window.mem1_uncached + 0x10900;
        CHECK(!bind_prepared(&session, &runtime, &fifo, reader, &dol, &extra, 0x1000, &video, alias,
                             orre_colosseum_functions, orre_colosseum_function_count));
    }
    reject_draw_bind = 1;
    CHECK(!bind_prepared(&session, &runtime, &fifo, reader, &dol, &extra, 0x1000, &video, draw_context,
                         orre_colosseum_functions, orre_colosseum_function_count));
    reject_draw_bind = 0;
    video.dtv = 2;
    CHECK(!bind_prepared(&session, &runtime, &fifo, reader, &dol, &extra, 0x1000, &video, draw_context,
                         orre_colosseum_functions, orre_colosseum_function_count));
    video.dtv = 0;
    CHECK(!session.runtime && !orre_dispatch_current() && !orre_gc6e01_rel_runtime_current() && !sdk.failed_lookup);
    CHECK(!DVDGetCurrentDiskID() && !draw_runtime && !runtime.source_count);

    CHECK(!bind_prepared(&session, &runtime, &fifo, reader, &dol, &extra, 0x1000,
                         &video, draw_context, NULL, 0));
    CHECK(bind_prepared(&session, &runtime, &fifo, reader, &dol, &extra, 0x1000, &video, draw_context,
                         orre_colosseum_functions, orre_colosseum_function_count));
    CHECK(init_fifo == orre_guest_mem1(&window, 0x803fcd58, 0x80));
    CHECK(session.dispatch == orre_dispatch_current() && session.dvd.dispatch == session.dispatch &&
          session.rel.dispatch == session.dispatch && orre_gc6e01_rel_runtime_current() == &session.rel &&
          session.draw_done_bound && draw_runtime == &runtime && session.video && runtime.source_count == 1);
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
        orre_gc6e01_set_error_handler(15, orre_guest_mem1(&window, 0x80003100, 1));
        return 1;
    }
    CHECK(!orre_runtime_unbind(&runtime));
    CHECK(!bind_prepared(&session, &runtime, &fifo, reader, &dol, &extra, 0x1000, &video, draw_context,
                         orre_colosseum_functions, orre_colosseum_function_count));
    CHECK(!orre_runtime_poll(&runtime) && !retrace.presented);
    void *game_context = orre_guest_mem1(&window, 0x80010c00, ORRE_CONTEXT_SIZE);
    OSSetCurrentContext(game_context);
    const unsigned char configuration[] = {0, 0, 0, 0, 0, 16, 0, 2, 0, 2, 0, 0, 0, 0, 0, 16, 0, 2};
    unsigned char *mode = orre_guest_mem1(&window, 0x80011000, 0x3c);
    memcpy(mode, configuration, sizeof(configuration));
    retrace.xfb = orre_guest_mem1(&window, 0x80011100, 64);
    VIInit();
    VIConfigure(mode);
    VISetNextFrameBuffer(retrace.xfb);
    VIFlush();
    CHECK(!VISetPreRetraceCallback((void *)(orre_guest_base + UINT32_C(0x801bff18))));
    CHECK(!VISetPostRetraceCallback((void *)(orre_guest_base + UINT32_C(0x801bfd10))));
    now = 16000000;
    CHECK(!orre_runtime_poll(&runtime) && !VIGetRetraceCount() && !VIGetCurrentFrameBuffer());
    now = 17000000;
    CHECK(orre_runtime_poll(&runtime) == 1 && VIGetRetraceCount() == 1 &&
          VIGetCurrentFrameBuffer() == retrace.xfb && OSGetCurrentContext() == game_context);
    now = 34000000;
    CHECK(orre_runtime_poll(&runtime) == 1 && VIGetRetraceCount() == 2 && retrace.post == 2 &&
          OSGetCurrentContext() == game_context);
    OrreTouchPad *touch = orre_touch_pad_open();
    CHECK(touch);
    OrrePadBackend backend = {.context = touch, .read = read_touch, .dispose = close_touch};
    CHECK(orre_pad_bind(&runtime, &backend) && PADInit());
    unsigned char *pad = orre_guest_mem1(&window, pad_address, ORRE_PAD_PORTS * 12);
    CHECK(pad && !PADRead(pad) && !pad[0] && !pad[1] && pad[22] == 0xff);
    orre_touch_pad_set_active(touch, 1);
    orre_touch_pad_button(touch, ORRE_PAD_A | ORRE_PAD_START, 1);
    orre_touch_pad_stick(touch, -56, 56);
    CHECK(!PADRead(pad) && pad[0] == 0x11 && !pad[1] && (int8_t)pad[2] == -56 && pad[3] == 56);
    orre_touch_pad_set_active(touch, 0);
    CHECK(!PADRead(pad) && !pad[0] && !pad[1] && !pad[2] && !pad[3]);
    CHECK(!orre_console_dispatch_error(&runtime, 15, draw_context, 0, 0));
    orre_gc6e01_set_error_handler(15, orre_guest_mem1(&window, 0x80006378, 1));
    CHECK(orre_console_dispatch_error(&runtime, 15, draw_context, 0x01020304, 0x89abcdef));
    CHECK(error_number == 15 && error_context == draw_context &&
          error_status == 0x01020304 && error_address == 0x89abcdef);
    CHECK(OSSetErrorHandler(15, 0x80003104) == 0x80006378);
    CHECK(orre_console_dispatch_error(&runtime, 15, draw_context, 0xb1, 0x81));
    CHECK(error_number == 15 && error_context == draw_context && error_status == 0xb1 && error_address == 0x81);
    CHECK(OSSetErrorHandler(15, 0) == 0x80003104);
    CHECK(!orre_console_dispatch_error(&runtime, 15, draw_context, 0, 0));
    DVDInit();
    char *path = orre_guest_mem1(&window, 0x80010000, 4);
    void *info = orre_guest_mem1(&window, 0x80010100, 60);
    char *bytes = orre_guest_mem1(&window, 0x80010200, 4);
    memcpy(path, "abc", 4);
    CHECK(DVDOpen(path, info) && DVDReadAsyncPrio(info, bytes, 4, 0, NULL, 2));
    CHECK(runtime.pending == 1 && !memcmp(bytes, "test", 4));
    unsigned char *exception_slot = orre_guest_mem1(&window, 0x80003020, 4);
    CHECK(exception_slot && !orre_read_be32(exception_slot));
    __OSSetExceptionHandler(8, orre_guest_mem1(&window, 0x800064a0, 4));
    CHECK(orre_read_be32(exception_slot) == 0x800064a0);
    reject_sdk_unbind = 1;
    CHECK(!orre_gc6e01_boot_session_unbind(&session) && sdk.failed_lookup && orre_dispatch_current() == &sdk);
    reject_sdk_unbind = 0;
    CHECK(orre_gc6e01_boot_session_unbind(&session) && orre_gc6e01_boot_session_unbind(&session));
    CHECK(!runtime.pending && !session.runtime && !orre_dispatch_current() && !DVDGetCurrentDiskID() &&
          !draw_runtime && !sdk.failed_lookup && !diagnostics && !runtime.source_count);
    CHECK(!orre_read_be32(exception_slot));
    CHECK(orre_read_be32((unsigned char *)info + 0xc) == 10);
    runtime.xd_diagnostic_mode = 0;
    now = 51000000;
    CHECK(!orre_runtime_poll(&runtime) && retrace.post == 2);
    CHECK(bind_prepared(&session, &runtime, &fifo, reader, &dol, &extra, 0x1000, &video, draw_context,
                         orre_colosseum_functions, orre_colosseum_function_count));
    CHECK(!VIGetRetraceCount() && !VIGetCurrentFrameBuffer());
    int32_t exit_code = -1;
    CHECK(!orre_gc6e01_boot_session_call(&session, NULL, &extra, &exit_code, error, sizeof error));
    CHECK(exit_code == -1 && extra.phase == 1);
#if defined(__APPLE__) && defined(__aarch64__)
    void *main_thread = orre_guest_mem1(&window, 0x80011400, 0x318);
    void *idle_context = orre_guest_mem1(&window, 0x80011800, ORRE_CONTEXT_SIZE);
    OrreThreads *threads = orre_threads_bind(&runtime, session.dispatch, main_thread, idle_context, error, sizeof error);
    CHECK(threads);
    OSInit();
    runtime.xd_startup_diagnostic = NULL;
    CHECK(orre_gc6e01_boot_session_call(&session, threads, &extra, &exit_code, error, sizeof error));
    CHECK(exit_code == 55 && extra.phase == 2 && !window.stack_in_use);
    CHECK(!orre_gc6e01_boot_session_call(&session, threads, &extra, &exit_code, error, sizeof error));
    CHECK(orre_threads_shutdown(threads, error, sizeof error));
#endif
    CHECK(!sdk.failed_lookup && orre_gc6e01_boot_session_unbind(&session) && orre_runtime_unbind(&runtime));
    OrreDiscBoot short_arena = boot;
    short_arena.arena_low = 0x81300000;
    CHECK(!orre_gc6e01_prepare_runtime(&runtime, &window, &short_arena, clock_ns, &now));
    CHECK(!orre_runtime_current() && !window.runtime_users);
    CHECK(orre_gc6e01_prepare_runtime(&runtime, &window, &boot, clock_ns, &now));
    CHECK(orre_gc6e01_arena_ready(&runtime) && orre_runtime_unbind(&runtime));
    orre_guest_window_close(&window);
    CHECK(!window.mem1);
    orre_disc_reader_close(reader);
    puts("合成GC6E01起動セッションで再走査通知・XFB切替・タッチ入力と解除を確認しました。");
    return 0;
}

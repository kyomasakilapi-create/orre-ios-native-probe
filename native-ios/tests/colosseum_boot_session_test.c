/* ディスク版照合で合成ISOを拒否したあと、照合後の同じ処理を直接検査する。 */
#include "../renderer-check/colosseum_boot_session.c"
#include "xd_console_control.h"
#include "xd_pad.h"
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Keep the production disc check on its normal path. Replace only the checked
 * handoff in this translation unit, once the synthetic ISO was rejected. */
static int bind_fixture(OrreGc6e01BootSession *, OrreRuntime *, OrreXdFifo *, OrreDiscReader *,
                        const OrreDiscDolMap *, const OrreExtraState *, const OrreGc6e01BootVideo *,
                        void *, const OrreFunctionEntry *, size_t);
#define orre_gc6e01_boot_session_bind_with_functions bind_fixture
#include "../renderer-check/colosseum_retail.c"
#undef orre_gc6e01_boot_session_bind_with_functions

#define CHECK(condition) do { \
    if (!(condition)) { fprintf(stderr, "GC6E01起動セッション %d: %s\n", __LINE__, #condition); return 1; } \
} while (0)

static unsigned calls, entry_calls, constructor_calls;
static void synthetic_constructor(void) { ++constructor_calls; }
static const unsigned char fixture_extra_byte = 0;
static const OrreNativeFunction fixture_constructors[] = {synthetic_constructor};
const OrreExtraImage orre_compiled_extra = {ORRE_EXTRA_BASE, &fixture_extra_byte, 1, NULL, 0, fixture_constructors, 1};
static void completed(void) { ++calls; }

/* A synthetic record separates data-selected menu dispatch from static linking. */
static void fixture_menu_handler(unsigned char *record) {
    orre_write_be32(record + 4, orre_read_be32(record + 4) + 1);
}

static void dispatch_fixture_menu(unsigned char *record) {
    const uint32_t address = orre_read_be32(record);
    void (*handler)(unsigned char *) = (void (*)(unsigned char *))
        colo_fn((void *)(orre_guest_base + address));
    handler(record);
}

static unsigned fixture_invalidations;
static void fixture_invalidate(void) { ++fixture_invalidations; }

static void dispatch_fixture_state(const unsigned char *record, uint32_t selected) {
    for (uint32_t mask; (mask = orre_read_be32(record)); record += 8) {
        if (!(mask & selected)) continue;
        const uint32_t address = orre_read_be32(record + 4);
        OrreNativeFunction native = (OrreNativeFunction)colo_fn((void *)(orre_guest_base + address));
        native();
    }
}

static const uint32_t fixture_heap_address = 0x80011300;
static unsigned fixture_heap_used;
int32_t OSCheckHeap(int32_t heap);

static void *fixture_allocate(uint32_t size, uint32_t alignment, uint32_t flags) {
    if (size != 24 || alignment != 32 || flags || fixture_heap_used) abort();
    fixture_heap_used = size;
    return (void *)(orre_guest_base + fixture_heap_address);
}

static void fixture_free(void *object) {
    if ((uintptr_t)object != orre_guest_base + fixture_heap_address || !fixture_heap_used) abort();
    fixture_heap_used = 0;
}

static uint32_t fixture_remain(void) { return 32 - fixture_heap_used; }
static uint32_t fixture_clear(void) {
    fixture_heap_used = 0;
    return fixture_remain();
}
static uint32_t fixture_owns(void *object) {
    return fixture_heap_used && (uintptr_t)object == orre_guest_base + fixture_heap_address;
}

static void *fixture_heap_callback(const unsigned char *table, unsigned slot) {
    uint32_t address = orre_read_be32(table + slot * 4);
    return colo_fn((void *)(address ? orre_guest_base + address : 0));
}

static int exercise_fixture_heap(OrreGuestWindow *window, int missing) {
    unsigned char *table = orre_guest_mem1(window, 0x80011280, 5 * 4);
    CHECK(table);
    orre_write_be32(table, missing ? 0x80003114 : 0x80003118);
    orre_write_be32(table + 4, 0x8000311c);
    orre_write_be32(table + 8, 0x80003120);
    orre_write_be32(table + 12, 0x80003124);
    orre_write_be32(table + 16, 0x80003128);
    void *(*allocate)(uint32_t, uint32_t, uint32_t) =
        (void *(*)(uint32_t, uint32_t, uint32_t))fixture_heap_callback(table, 0);
    void *object = allocate(24, 32, 0);
    CHECK(!missing && object == orre_guest_mem1(window, fixture_heap_address, 24));
    void (*release)(void *) = (void (*)(void *))fixture_heap_callback(table, 1);
    uint32_t (*clear)(void) = (uint32_t (*)(void))fixture_heap_callback(table, 2);
    uint32_t (*remain)(void) = (uint32_t (*)(void))fixture_heap_callback(table, 3);
    uint32_t (*owns)(void *) = (uint32_t (*)(void *))fixture_heap_callback(table, 4);
    CHECK(owns(object) == 1 && owns(table) == 0 && remain() == 8);
    release(object);
    CHECK(owns(object) == 0 && remain() == 32);
    CHECK(allocate(24, 32, 0) == object && clear() == 32 && !fixture_heap_used);
    return 0;
}

static int exercise_os_heap(OrreGuestWindow *window) {
    const uint32_t base = 0x80011400;
    unsigned char *globals = orre_guest_mem1(window, 0x8047a6e8, 16);
    unsigned char *descriptor = orre_guest_mem1(window, 0x80011340, 24);
    unsigned char *cells = orre_guest_mem1(window, base, 0x100);
    CHECK(globals && descriptor && cells);
    orre_write_be32(globals, 0x80011340);
    orre_write_be32(globals + 4, 2);
    orre_write_be32(globals + 8, base);
    orre_write_be32(globals + 12, base + 0x100);
    orre_write_be32(descriptor, 0x100);
    orre_write_be32(descriptor + 4, base);
    orre_write_be32(descriptor + 8, base + 0x40);
    orre_write_be32(descriptor + 12, UINT32_MAX);
    orre_write_be32(cells + 4, base + 0x80);
    orre_write_be32(cells + 8, 0x40);
    orre_write_be32(cells + 0x48, 0x40);
    orre_write_be32(cells + 0x80, base);
    orre_write_be32(cells + 0x88, 0x80);
    unsigned char before[0x100];
    memcpy(before, cells, sizeof before);
    CHECK(OSCheckHeap(0) == 0x80 && OSCheckHeap(1) == -1 && OSCheckHeap(2) == -1 && OSCheckHeap(-1) == -1);
    CHECK(!memcmp(before, cells, sizeof before));
    orre_write_be32(cells + 4, base + 0x100);
    CHECK(OSCheckHeap(0) == -1);
    orre_write_be32(cells + 4, base + 0x80);
    orre_write_be32(cells + 0x80, base + 0x40);
    CHECK(OSCheckHeap(0) == -1);
    orre_write_be32(cells + 0x80, base);
    orre_write_be32(cells + 0x84, base);
    CHECK(OSCheckHeap(0) == -1);
    orre_write_be32(cells + 0x84, 0);
    orre_write_be32(cells + 0x88, 0x60);
    CHECK(OSCheckHeap(0) == -1);
    orre_write_be32(descriptor + 4, 0);
    orre_write_be32(descriptor + 8, 0);
    orre_write_be32(descriptor, 0);
    CHECK(OSCheckHeap(0) == 0);
    return 0;
}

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
    ++entry_calls;
    return 55;
}

const OrreFunctionEntry orre_colosseum_functions[] = {
    {0x80003100, completed, "synthetic", "", "v"},
    {0x80003104, (OrreNativeFunction)handle_xd_error, "synthetic fixed-argument handler", NULL, "vipii"},
    {0x80003108, (OrreNativeFunction)fixture_menu_handler, "synthetic menu handler", NULL, "vp"},
    {0x8000310c, fixture_invalidate, "synthetic state handler", "", "v"},
    {0x80003118, (OrreNativeFunction)fixture_allocate, "synthetic allocate", NULL, "piii"},
    {0x8000311c, (OrreNativeFunction)fixture_free, "synthetic free", NULL, "vp"},
    {0x80003120, (OrreNativeFunction)fixture_clear, "synthetic clear", NULL, "i"},
    {0x80003124, (OrreNativeFunction)fixture_remain, "synthetic remain", NULL, "i"},
    {0x80003128, (OrreNativeFunction)fixture_owns, "synthetic owns", NULL, "ip"},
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
static OrreXdFifo retail_fifo;
static OrreGuestWindow *retail_window;
static unsigned retail_opened, retail_closed, retail_stages;
static int retail_started, reject_renderer, retail_delegated;

int orre_renderer_memory_acquire(OrreGuestWindow *window) {
    if (!window || retail_window) return 0;
    retail_window = window;
    return 1;
}
int orre_renderer_memory_set_execution_check(int (*owns)(const void *), const void *context) {
    return retail_window && (!owns || owns(context));
}
int orre_renderer_memory_release(void) {
    if (!retail_window || retail_started || retail_fifo.window) return 0;
    retail_window = NULL;
    return 1;
}
OrreXdFifo *orre_xd_fifo_open(OrreRuntime *runtime) {
    if (!retail_started || retail_window != runtime->window || retail_fifo.window) return NULL;
    retail_fifo.window = retail_window;
    ++retail_opened;
    return &retail_fifo;
}
int orre_xd_fifo_close(OrreXdFifo *fifo) {
    if (fifo != &retail_fifo || init_fifo || !retail_started || !retail_fifo.window) return 0;
    fifo->window = NULL;
    ++retail_closed;
    return 1;
}
static int start_retail_renderer(void *unused) {
    (void)unused;
    if (!retail_window || retail_started || reject_renderer) return 0;
    retail_started = 1;
    return 1;
}
static void stop_retail_renderer(void *unused) {
    (void)unused;
    if (!retail_started || !retail_window || retail_fifo.window) abort();
    retail_started = 0;
}
static void retail_stage(void *unused, const char *message) {
    (void)unused;
    if (!message || !strstr(message, "GC6E01")) abort();
    ++retail_stages;
}
static int bind_fixture(OrreGc6e01BootSession *session, OrreRuntime *runtime, OrreXdFifo *fifo,
                        OrreDiscReader *reader, const OrreDiscDolMap *dol, const OrreExtraState *extra,
                        const OrreGc6e01BootVideo *video, void *draw_context, const OrreFunctionEntry *functions, size_t count) {
    if (orre_gc6e01_boot_session_bind_with_functions(session, runtime, fifo, reader, dol, extra,
            video, draw_context, functions, count)) abort();
    retail_delegated = 1;
    return bind_prepared(session, runtime, fifo, reader, dol, extra, 0x1000, video, draw_context, functions, count);
}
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
    const int missing_pre_retrace = argc == 2 && !strcmp(argv[1], "--missing-pre-retrace");
    const int missing_state = argc == 2 && !strcmp(argv[1], "--missing-state-handler");
    const int missing_heap = argc == 2 && !strcmp(argv[1], "--missing-heap-allocator");
    CHECK(argc == 1 || missing || quiet || wrong_handler || missing_pre_retrace || missing_state || missing_heap);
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
    if (missing || missing_state || missing_heap) runtime.xd_startup_call_failure = report;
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
    // The last row is the pre-retrace slot that was absent from the build 59 product table.
    const size_t retained_count = orre_colosseum_function_count - (missing_pre_retrace ? 1 : 0);
    CHECK(bind_prepared(&session, &runtime, &fifo, reader, &dol, &extra, 0x1000, &video, draw_context,
                         orre_colosseum_functions, retained_count));
    CHECK(init_fifo == orre_guest_mem1(&window, 0x803fcd58, 0x80));
    CHECK(session.dispatch == orre_dispatch_current() && session.dvd.dispatch == session.dispatch &&
          session.rel.dispatch == session.dispatch && orre_gc6e01_rel_runtime_current() == &session.rel &&
          session.draw_done_bound && draw_runtime == &runtime && session.video && runtime.source_count == 1);
    CHECK(!session.dvd.initialized && !orre_dispatch_lookup(session.dispatch, 0x81c00040) &&
          orre_dispatch_lookup(session.dispatch, 0x80003100) == completed && !calls);
    CHECK(!!sdk.failed_lookup == !quiet && !diagnostics);
    unsigned char *menu = orre_guest_mem1(&window, 0x80011240, 8);
    CHECK(menu);
    orre_write_be32(menu, 0x80003108);
    orre_write_be32(menu + 4, 0);
    dispatch_fixture_menu(menu);
    CHECK(orre_read_be32(menu + 4) == 1 && !diagnostics);
    unsigned char *state = orre_guest_mem1(&window, 0x80011250, 24);
    CHECK(state);
    orre_write_be32(state, 0x100);
    orre_write_be32(state + 4, 0x8000310c);
    orre_write_be32(state + 8, 0x200);
    orre_write_be32(state + 12, 0x80003110);
    orre_write_be32(state + 16, 0);
    orre_write_be32(state + 20, 0);
    dispatch_fixture_state(state, 0x100);
    CHECK(fixture_invalidations == 1 && !diagnostics);
    if (missing_state) {
        CHECK(signal(SIGABRT, expect_abort) != SIG_ERR);
        dispatch_fixture_state(state, UINT32_MAX);
        return 1;
    }
    if (missing_heap) CHECK(signal(SIGABRT, expect_abort) != SIG_ERR);
    CHECK(!exercise_fixture_heap(&window, missing_heap) && !diagnostics);
    CHECK(!exercise_os_heap(&window) && !diagnostics);
    if (missing || quiet) {
        CHECK(signal(SIGABRT, expect_abort) != SIG_ERR);
        orre_write_be32(menu, 0x81c00040);
        dispatch_fixture_menu(menu);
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
    if (missing_pre_retrace) CHECK(signal(SIGABRT, expect_abort) != SIG_ERR);
    CHECK(!VISetPreRetraceCallback((void *)(orre_guest_base + UINT32_C(0x801bff18))));
    CHECK(!missing_pre_retrace);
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
    CHECK(orre_gc6e01_arena_ready(&runtime));
    OrreTouchPad *retail_touch = orre_touch_pad_open();
    CHECK(retail_touch);
    const OrrePadBackend retail_pad = {.context = retail_touch, .read = read_touch, .dispose = close_touch};
    const OrreGc6e01RetailHost retail_host = {NULL, start_retail_renderer, stop_retail_renderer,
                                              present_frame, retail_stage, &retail_pad, NULL};
    exit_code = -1;
#if defined(__APPLE__) && defined(__aarch64__)
    CHECK(orre_gc6e01_retail_enter(&runtime, reader, &dol, &retail_host, &exit_code, error, sizeof(error)));
    CHECK(exit_code == 55 && entry_calls == 2 && constructor_calls == 1 && retail_delegated);
    CHECK(retail_opened == 1 && retail_closed == 1 && retail_stages == 3 && !window.stack_in_use);
    CHECK(!orre_gc6e01_retail_enter(&runtime, reader, &dol, &retail_host, &exit_code, error, sizeof(error)));
    CHECK(entry_calls == 2 && constructor_calls == 1 && retail_stages == 3);
#else
    reject_renderer = 1;
    CHECK(!orre_gc6e01_retail_enter(&runtime, reader, &dol, &retail_host, &exit_code, error, sizeof(error)));
    CHECK(exit_code == -1 && !entry_calls && !constructor_calls && !retail_delegated && !retail_opened);
#endif
    CHECK(!retail_window && !init_fifo && !draw_runtime && !retail_started && !orre_dispatch_current());
    CHECK(!orre_gc6e01_rel_runtime_current() && !DVDGetCurrentDiskID());
    CHECK(!runtime.xd_startup_diagnostic && !runtime.xd_startup_context);
    CHECK(orre_runtime_unbind(&runtime));
#if defined(__APPLE__) && defined(__aarch64__)
    puts("合成GC6E01製品入口：関数表登録、ゲスト入口1回、再入拒否、解除を確認しました。");
#else
    puts("合成GC6E01製品入口：Metal開始失敗後の解除を確認しました。");
#endif
    orre_guest_window_close(&window);
    CHECK(!window.mem1);
    orre_disc_reader_close(reader);
    puts("合成GC6E01起動セッションで再走査通知・XFB切替・タッチ入力と解除を確認しました。");
    return 0;
}

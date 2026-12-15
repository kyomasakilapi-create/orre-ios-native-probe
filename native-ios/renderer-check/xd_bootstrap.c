#include "xd_bootstrap.h"
#include "dvd_services.h"
#include "guest_bridge.h"
#include "guest_stack.h"
#include "gx_copy.h"
#include "os_alarm.h"
#include "os_context.h"
#include "os_threads.h"
#include "xd_card.h"
#include "xd_fifo_sdk.h"
#include "xd_render_diagnostics.h"
#include <stdio.h>
#if defined(__APPLE__)
#include <dlfcn.h>
#endif
#include <stdlib.h>
#include <string.h>

extern const OrreExtraImage orre_compiled_extra;
void colo_game_main(int32_t argc, void *argv);

typedef struct {
    const OrreXdBootHost *host;
    OrreGuestWindow memory;
    OrreRuntime runtime;
    OrreDvd dvd;
    OrreExtraState extra;
    OrreXdFifo *fifo;
    OrreThreads *threads;
    OrreAlarms *alarms;
    OrreVideo *video;
    OrreGXCopy *copy;
    char *error;
    size_t error_size;
    uint64_t recorded_steps;
    int owns_memory, renderer, sdk, dvd_bound;
} BootSession;

static int failed(BootSession *session, const char *message) {
    if (session->error && session->error_size) snprintf(session->error, session->error_size, "%s", message);
    return 0;
}

static void phase(BootSession *session, OrreXdBootPhase current) {
    if (session->host->milestone) session->host->milestone(session->host->context, current);
}

static void startup_checkpoint(void *context, uint32_t step) {
    _Static_assert(ORRE_XD_STARTUP_LAST - ORRE_XD_FIRST_DRAW < 64, "起動段階を保存するビットの範囲");
    BootSession *session = context;
    if (step < ORRE_XD_STARTUP_FIRST || step > ORRE_XD_STARTUP_LAST) return;
    if (step >= ORRE_XD_FIRST_DRAW) {
        const uint64_t flag = UINT64_C(1) << (step - ORRE_XD_FIRST_DRAW);
        if (session->recorded_steps & flag) return;
        session->recorded_steps |= flag;
    }
    phase(session, (OrreXdBootPhase)step);
}
static void startup_diagnostic(void *context, const char *message) {
    BootSession *session = context;
    if (session->host->diagnostic) session->host->diagnostic(session->host->context, message);
}

static void startup_call_failure(void *context, const char *message) {
    BootSession *session = context;
    if (session->host->call_failure) session->host->call_failure(session->host->context, message);
    else startup_diagnostic(context, message);
}

static int take_warning_a(void *context) {
    BootSession *session = context;
    return session->host->take_warning_a && session->host->take_warning_a(session->host->context);
}

static unsigned frame_lifecycle(void *context) {
    BootSession *session = context;
    return session->host->frame_lifecycle(session->host->context);
}

static int resume_fast(void *context) {
    BootSession *session = context;
    return session->host->resume_fast(session->host->context);
}

static int bind_retail_runtime(BootSession *session, const OrreDiscBoot *boot) {
    /* 固定移植版の COLO_XD_ARENA_HI。DOLの配置範囲と物理メモリーの公称値は24MiBのまま。 */
    void *ceiling = orre_guest_main(&session->memory, UINT32_C(0x81c00000), 0);
    if (!ceiling || !orre_runtime_bind(&session->runtime, &session->memory, boot, orre_host_monotonic_ns, NULL))
        return failed(session, "DOLのメモリー配置からOSを初期化できません。");
    OSSetArenaHi(ceiling);
    session->runtime.xd_startup_checkpoint = startup_checkpoint;
    session->runtime.xd_startup_diagnostic = startup_diagnostic;
    session->runtime.xd_startup_call_failure = startup_call_failure;
    session->runtime.xd_startup_context = session;
    session->runtime.xd_japanese = session->host->japanese;
    session->runtime.xd_field_save = session->host->field_save;
    session->runtime.xd_diagnostic_mode = session->host->diagnostic_mode;
    session->runtime.xd_take_warning_a = take_warning_a;
    if (session->host->resume_fast) session->runtime.xd_resume_fast = resume_fast;
    if (session->host->frame_lifecycle) {
        session->runtime.xd_frame_lifecycle = frame_lifecycle;
        const unsigned generation = frame_lifecycle(session);
        session->runtime.xd_frame.time_generation = generation;
        session->runtime.xd_frame.whole_generation = generation;
    }
    if (session->host->pad_backend && !orre_pad_bind(&session->runtime, session->host->pad_backend))
        return failed(session, "ゲーム入力を初期化できません。");
    return 1;
}

static void *enter_original(void *context) {
    BootSession *session = context;
    if (!orre_extra_initialize(&session->extra, session->error, session->error_size)) return NULL;
    phase(session, ORRE_XD_CONSTRUCTORS_DONE);
    phase(session, ORRE_XD_ORIGINAL_ENTERED);
    colo_game_main(0, NULL);
    phase(session, ORRE_XD_ORIGINAL_RETURNED);
    return session;
}

static void missing_function(uint32_t address, const void *caller) {
    unsigned long long offset = 0;
#if defined(__APPLE__)
    Dl_info image = {0};
    if (dladdr(caller, &image) && image.dli_fbase) offset = (uintptr_t)caller - (uintptr_t)image.dli_fbase;
#else
    (void)caller;
#endif
    char message[160];
    snprintf(message, sizeof message, "関数表が間接呼出しを拒否しました。要求=%08x 呼出し元=+0x%llx", address, offset);
    orre_xd_startup_diagnostic(message);
}

extern void orre_sms_GXSetDrawSync(uint16_t token);
extern void (*orre_sms_GXSetDrawSyncCallback(void (*callback)(uint16_t)))(uint16_t);

static void emit_draw_sync(uint16_t token) {
    int32_t interrupts = OSDisableInterrupts();
    orre_sms_GXSetDrawSync(token);
    orre_xd_GXFlush();
    OSRestoreInterrupts(interrupts);
}

static int initialize_services(BootSession *session, OrreDiscReader *reader, const OrreDiscRevision *revision) {
    OrreRuntime *runtime = &session->runtime;
    const uint32_t support = orre_guest_low_alloc(&session->memory, 0x1400);
    unsigned char *storage = orre_guest_pointer(&session->memory, support, 0x1400);
    if (!support || !storage) return failed(session, "OSの文脈・キュー領域を確保できません。");
    session->owns_memory = orre_renderer_memory_acquire(&session->memory);
    if (!session->owns_memory) return failed(session, "Metalにゲストメモリーを登録できません。");
    session->renderer = session->host->start_renderer(session->host->context);
    if (!session->renderer) return failed(session, "Metalの初期化に失敗しました。");
    if (session->host->resume_fast) orre_sms_gx_set_resume_fast(orre_xd_resume_fast_active);
    orre_sms_gx_diagnostics_enable(session->host->trace_frames || session->host->diagnostic_mode);
    if (session->host->diagnostic_mode) orre_sms_gx_diagnostics_set_fatal(orre_xd_report_renderer_fatal);
    session->fifo = orre_xd_fifo_open(runtime);
    if (!session->fifo) return failed(session, "GX FIFOを確保できません。");
    session->sdk = orre_retail_bind_fifo(session->fifo, revision, &session->extra);
    OrreDispatchState *dispatch = orre_xd_fifo_sdk_game_dispatch();
    if (!session->sdk || !dispatch) return failed(session, "原作の関数表をGXとOSへ登録できません。");
    if (session->host->diagnostic_mode) dispatch->failed_lookup = missing_function;
    session->threads = orre_threads_bind(runtime, dispatch, storage, storage + 0x400,
                                         session->error, session->error_size);
    if (!session->threads) return 0;
    if (!orre_renderer_memory_set_execution_check(orre_threads_has_execution, session->threads))
        return failed(session, "描画処理をゲームのスレッド制御に接続できません。");
    session->alarms = orre_alarms_bind(runtime, dispatch, storage + 0x800, session->error, session->error_size);
    if (!session->alarms) return 0;
    session->video = orre_video_bind(runtime, dispatch, storage + 0xb00, storage + 0xb20, 0,
                                     session->host->present, session->host->context, session->error, session->error_size);
    if (!session->video) return 0;
    session->copy = orre_gx_copy_bind(runtime, dispatch, 640, 528, storage + 0xe00,
                                      session->error, session->error_size);
    if (!session->copy) return 0;
    orre_gx_copy_set_sync_backend(session->copy, emit_draw_sync);
    orre_sms_GXSetDrawSyncCallback(orre_gx_copy_gpu_sync);
    session->dvd_bound = orre_dvd_bind(&session->dvd, runtime, dispatch, reader);
    if (!session->dvd_bound) return failed(session, "原作ディスクをDVDサービスへ登録できません。");
    OSInit();
    DVDInit();
    phase(session, ORRE_XD_SERVICES_READY);
    return 1;
}

static int run_original(BootSession *session, OrreDiscReader *reader) {
    OrreDiscRevision revision;
    OrreDiscBoot boot;
    if (!orre_disc_reader_revision(reader, &revision) || !orre_disc_revision_is_pinned_xd(&revision))
        return failed(session, "原作ディスクの版とDOLのハッシュが固定版に一致しません。");
    phase(session, ORRE_XD_DISC_VERIFIED);
    if (!orre_guest_window_open(&session->memory)) return failed(session, orre_guest_window_error());
    if (!orre_disc_reader_load_mem1(reader, session->memory.mem1, ORRE_MEM1_SIZE, &boot))
        return failed(session, orre_disc_reader_error(reader));
    if (!bind_retail_runtime(session, &boot)) return 0;
    if (!orre_extra_load(&session->memory, &orre_compiled_extra, &session->extra, session->error, session->error_size) ||
        !initialize_services(session, reader, &revision)) return 0;
    void *returned = NULL;
    return orre_guest_stack_call(&session->memory, enter_original, session, &returned,
                                  session->error, session->error_size) && returned == session;
}

static void shutdown_threads(BootSession *session) {
    if (!session->threads) return;
    if (!orre_renderer_memory_set_execution_check(NULL, NULL) ||
        !orre_threads_shutdown(session->threads, session->error, session->error_size)) abort();
    session->threads = NULL;
}

static void release(BootSession *session) {
    /* 待機中の子を終了してから、割り込みで使用する文脈と関数表を解放する。 */
    shutdown_threads(session);
    if (orre_runtime_active(&session->runtime) && !orre_xd_card_shutdown(&session->runtime)) abort();
    if (session->dvd_bound && !orre_dvd_shutdown(&session->dvd)) abort();
    if (session->copy) {
        orre_sms_GXSetDrawSyncCallback(NULL);
        if (!orre_gx_copy_shutdown(session->copy)) abort();
    }
    if (session->video && !orre_video_shutdown(session->video)) abort();
    if (session->alarms && !orre_alarms_shutdown(session->alarms)) abort();
    if (session->sdk && !orre_xd_fifo_sdk_unbind()) abort();
    if (session->fifo && !orre_xd_fifo_close(session->fifo)) abort();
    if (session->renderer) {
        if (session->host->resume_fast) orre_sms_gx_set_resume_fast(NULL);
        session->host->stop_renderer(session->host->context);
        orre_sms_gx_diagnostics_set_fatal(NULL);
    }
    if (session->owns_memory && !orre_renderer_memory_release()) abort();
    if (orre_runtime_active(&session->runtime) &&
        (!orre_runtime_clear_events(&session->runtime) || !orre_runtime_unbind(&session->runtime))) abort();
    orre_guest_window_close(&session->memory);
}

int orre_xd_boot_retail(OrreDiscReader *reader, const OrreXdBootHost *host, char *error, size_t capacity) {
    BootSession session = {.host=host, .error=error, .error_size=error ? capacity : 0};
    if (!reader || !host || !host->start_renderer || !host->stop_renderer)
        return failed(&session, "原作起動のディスクまたはMetalの設定がありません。");
    int result = run_original(&session, reader);
    release(&session);
    return result;
}

#ifdef ORRE_XD_BOOT_SELFTEST
static void selftest_checkpoint(void *context, OrreXdBootPhase current) {
    *(unsigned *)context = (unsigned)current;
}

int orre_xd_boot_memory_selftest(void) {
    unsigned checkpoint = 0;
    const OrreXdBootHost host = {.context = &checkpoint, .milestone = selftest_checkpoint};
    BootSession session = {.host = &host};
    const OrreDiscBoot synthetic = {.arena_low = 0x80500000, .arena_high = 0x81700000};
    int ready = orre_guest_window_open(&session.memory) && bind_retail_runtime(&session, &synthetic);
    if (ready) {
        OSInit();
        orre_xd_startup_checkpoint(ORRE_XD_STARTUP_FIRST);
        orre_xd_startup_checkpoint(ORRE_XD_STARTUP_LAST + 1);
        ready = checkpoint == ORRE_XD_STARTUP_FIRST && OSGetPhysicalMemSize() == ORRE_MEM1_SIZE &&
                OSGetArenaHi() == orre_guest_main(&session.memory, 0x81c00000, 0) &&
                OSAllocFromArenaHi(32, 32) == orre_guest_main(&session.memory, 0x81bfffe0, 32);
    }
    if (orre_runtime_active(&session.runtime) && !orre_runtime_unbind(&session.runtime)) ready = 0;
    orre_guest_window_close(&session.memory);
    return ready;
}

#include "../app/xd_touch_geometry.h"

static int test_touch_geometry(void) {
    for (unsigned layout = 0; layout < OrreTouchLayoutCount; ++layout) {
        OrreTouchPlacement placements[OrreTouchRegionCount];
        orre_touch_default_layout(layout, placements);
        for (unsigned i = 0; i < OrreTouchRegionCount; ++i)
            if (!orre_touch_placement_fits(placements, layout, i, placements[i])) return 0;
        if (orre_touch_placement_fits(placements, layout, OrreTouchAIndex, placements[OrreTouchBIndex])) return 0;
        const OrreTouchPlacement a = placements[OrreTouchAIndex], b = placements[OrreTouchBIndex];
        const OrreTouchPlacement movement = placements[OrreTouchStickIndex];
        if (layout == OrreTouchTwoHands) {
            if (movement.x != 59 || movement.y != 165 || movement.diameter != 106) return 0;
        } else {
            const double x = layout == OrreTouchRightHand ? 123 : 238;
            const double gap = layout == OrreTouchRightHand ? 22 : 102;
            if (movement.x != x || movement.y != 207 || movement.diameter != 108 ||
                fabs(movement.x - b.x) - (movement.diameter + b.diameter) / 2 != gap) return 0;
        }
        if (a.diameter != b.diameter || b.x >= a.x || b.y <= a.y) return 0;
    }
    const uint16_t expected[] = {ORRE_PAD_RIGHT, ORRE_PAD_RIGHT | ORRE_PAD_UP, ORRE_PAD_UP,
        ORRE_PAD_UP | ORRE_PAD_LEFT, ORRE_PAD_LEFT, ORRE_PAD_LEFT | ORRE_PAD_DOWN, ORRE_PAD_DOWN,
        ORRE_PAD_DOWN | ORRE_PAD_RIGHT};
    for (unsigned i = 0; i < 8; ++i) {
        for (int delta = -22; delta <= 22; ++delta) {
            const double angle = ((int)i * 45 + delta) * 0.0174532925199433;
            const double x = 32 * cos(angle), y = -32 * sin(angle);
            if (orre_touch_direction(x, y) != expected[i]) return 0;
            OrreTouchContact movement = {.origin_x = 100, .origin_y = 120};
            orre_touch_move_dpad_axes(&movement, 100 + x, 120 + y);
            if (orre_touch_direction(movement.x, -movement.y) != expected[i]) return 0;
            if (hypot(movement.x, movement.y) < 125) return 0;
        }
    }
    if (orre_touch_direction(3, 3)) return 0;

    OrreTouchContacts touches = {0};
    OrreTouchContact *stick = orre_touch_begin_contact(&touches, 1, OrreTouchStick, 70, 200);
    OrreTouchContact *a = orre_touch_begin_contact(&touches, 2, ORRE_PAD_A, 280, 200);
    OrreTouchContact *second_a = orre_touch_begin_contact(&touches, 3, ORRE_PAD_A, 284, 200);
    OrreTouchContact *dpad = orre_touch_begin_contact(&touches, 4, OrreTouchDPad, 260, 50);
    OrreTouchContact *c = orre_touch_begin_contact(&touches, 6, OrreTouchCStick, 170, 50);
    if (!stick || !a || !second_a || !dpad || !c ||
        orre_touch_begin_contact(&touches, 7, OrreTouchCStick, 164, 52) ||
        orre_touch_begin_contact(&touches, 5, OrreTouchStick, 40, 240)) return 0;
    OrreTouchPadSnapshot state = orre_touch_contacts_state(&touches);
    if (!state.stick_held || state.x || state.y || state.buttons != ORRE_PAD_A) return 0;
    orre_touch_contact_move(stick, 72, 201, 1);
    state = orre_touch_contacts_state(&touches);
    if (state.x || state.y) return 0;
    orre_touch_contact_move(stick, 70, 128, 0);
    orre_touch_contact_move(c, 210, 50, 0);
    orre_touch_contact_move(dpad, 282, 72, 1);
    *a = (OrreTouchContact){0};
    state = orre_touch_contacts_state(&touches);
    if (state.x || state.y != 127 || !state.substick_held || state.cx != 127 || state.cy ||
        state.buttons != (ORRE_PAD_A | ORRE_PAD_DOWN | ORRE_PAD_RIGHT)) return 0;
    orre_touch_contact_move(second_a, 350, 205, 0);
    *dpad = (OrreTouchContact){0};
    orre_touch_contact_move(stick, -10, 200, 0);
    state = orre_touch_contacts_state(&touches);
    if (state.x != -127 || state.y || state.buttons) return 0;
    *stick = (OrreTouchContact){0};
    *c = (OrreTouchContact){0};
    state = orre_touch_contacts_state(&touches);
    return !state.stick_held && !state.x && !state.y && !state.substick_held && !state.cx && !state.cy && !state.buttons;
}

typedef struct {
    OrreTouchPad *touch;
    const OrrePadSample *controller;
} PadFixture;

static void read_test_pad(void *context, OrrePadSample samples[ORRE_PAD_PORTS], int polling) {
    const PadFixture *fixture = context;
    samples[0] = orre_touch_pad_sample(fixture->touch, fixture->controller, polling);
}

static void latch_test_pad(void *context) {
    const PadFixture *fixture = context;
    orre_touch_pad_latched(fixture->touch);
}

int32_t PADInit(void);
uint32_t PADRead(void *status);
int32_t PADRecalibrate(uint32_t mask);
uint32_t SIProbe(int32_t channel);

static uint16_t test_pad_buttons(const uint8_t *status) {
    return (uint16_t)((status[0] << 8) | status[1]);
}

int orre_xd_boot_pad_selftest(void) {
    if (!test_touch_geometry()) return 0;
    PadFixture fixture = {.touch = orre_touch_pad_open()};
    if (!fixture.touch) return 0;
    const OrrePadBackend pad = {.context = &fixture, .read = read_test_pad, .latched = latch_test_pad};
    const OrreXdBootHost host = {.pad_backend = &pad};
    BootSession session = {.host = &host};
    const OrreDiscBoot synthetic = {.arena_low = 0x80500000, .arena_high = 0x81700000};
    int ok = orre_guest_window_open(&session.memory) && bind_retail_runtime(&session, &synthetic);
    if (ok) {
        uint8_t *status = orre_guest_mem1(&session.memory, 0x80501000, ORRE_PAD_PORTS * 12);
        orre_touch_pad_set_active(fixture.touch, 1);
        ok = PADInit();
        orre_touch_pad_button(fixture.touch, ORRE_PAD_START, 1);
        orre_touch_pad_button(fixture.touch, ORRE_PAD_START, 0);
        ok = ok && SIProbe(0) == UINT32_C(0x09000000) && SIProbe(1) == 8;
        PADRead(status);
        ok = ok && test_pad_buttons(status) == ORRE_PAD_START && status[10] == 0 && status[22] == 0xff;
        orre_xd_pad_latched(2);
        PADRead(status);
        ok = ok && test_pad_buttons(status) == ORRE_PAD_START;
        // 前の押下を取り込む直前に同じボタンをもう一度押しても、次の取得に残る。
        orre_touch_pad_button(fixture.touch, ORRE_PAD_START, 1);
        orre_touch_pad_button(fixture.touch, ORRE_PAD_START, 0);
        orre_xd_pad_latched(1);
        PADRead(status);
        ok = ok && test_pad_buttons(status) == ORRE_PAD_START;
        orre_xd_pad_latched(1);
        PADRead(status);
        ok = ok && test_pad_buttons(status) == 0;

        OrrePadSample controller = {.connected = 1, .buttons = ORRE_PAD_B, .stick_x = -30, .stick_y = 20};
        fixture.controller = &controller;
        orre_touch_pad_button(fixture.touch, ORRE_PAD_A | ORRE_PAD_UP | ORRE_PAD_R, 1);
        orre_touch_pad_stick(fixture.touch, 79, -52);
        PADRead(status);
        ok = ok && test_pad_buttons(status) == (ORRE_PAD_A | ORRE_PAD_B | ORRE_PAD_UP | ORRE_PAD_R) &&
            (int8_t)status[2] == 79 && (int8_t)status[3] == -52 && status[7] == 255;
        orre_xd_pad_latched(1);
        PADRead(status);
        ok = ok && test_pad_buttons(status) == (ORRE_PAD_A | ORRE_PAD_B | ORRE_PAD_UP | ORRE_PAD_R);
        orre_touch_pad_button(fixture.touch, ORRE_PAD_A | ORRE_PAD_UP | ORRE_PAD_R, 0);
        orre_touch_pad_stick(fixture.touch, 0, 0);
        PADRead(status);
        ok = ok && test_pad_buttons(status) == ORRE_PAD_B && (int8_t)status[2] == -30 && status[3] == 20;

        orre_touch_pad_button(fixture.touch, ORRE_PAD_A, 1);
        orre_touch_pad_stick(fixture.touch, 90, 0);
        orre_touch_pad_set_active(fixture.touch, 0);
        PADRead(status);
        ok = ok && test_pad_buttons(status) == 0 && status[2] == 0 && status[10] == 0;
        orre_touch_pad_set_active(fixture.touch, 1);
        PADRead(status);
        ok = ok && test_pad_buttons(status) == 0 && status[2] == 0;
        controller = (OrrePadSample){.connected = 1};
        PADRead(status);
        controller.buttons = ORRE_PAD_START;
        PADRead(status);
        ok = ok && test_pad_buttons(status) == ORRE_PAD_START;
        fixture.controller = NULL;
        PADRead(status);
        ok = ok && test_pad_buttons(status) == 0 && status[10] == 0;
        OrreTouchPadSnapshot input = {.buttons = ORRE_PAD_A | ORRE_PAD_UP | ORRE_PAD_RIGHT,
                                     .x = 18, .y = 126, .stick_held = 1};
        orre_touch_pad_set_state(fixture.touch, input, 0);
        input.buttons = ORRE_PAD_A | ORRE_PAD_DOWN;
        orre_touch_pad_set_state(fixture.touch, input, 0);
        PADRead(status);
        ok = ok && test_pad_buttons(status) == (ORRE_PAD_A | ORRE_PAD_DOWN) &&
            status[2] == 18 && status[3] == 126 && !status[4] && !status[5];
        input.buttons = ORRE_PAD_A;
        orre_touch_pad_set_state(fixture.touch, input, 1);
        PADRead(status);
        ok = ok && test_pad_buttons(status) == ORRE_PAD_A;
        const OrreTouchPadSnapshot measured = orre_touch_pad_snapshot(fixture.touch);
        ok = ok && measured.last_delivery_ns && measured.forced_releases == 2;
        orre_touch_pad_set_state(fixture.touch, (OrreTouchPadSnapshot){0}, 1);
        PADRead(status);
        ok = ok && test_pad_buttons(status) == 0 && !status[2] && !status[3];

        fixture.controller = &controller;
        controller = (OrrePadSample){.connected = 1, .stick_x = 20, .stick_y = -10, .substick_x = 50};
        PADRecalibrate(UINT32_C(0x80000000));
        controller.substick_x = 70;
        orre_touch_pad_set_state(fixture.touch, (OrreTouchPadSnapshot){.stick_held = 1}, 0);
        PADRead(status);
        ok = ok && !status[2] && !status[3] && status[4] == 20;
        input = (OrreTouchPadSnapshot){.x = -127, .y = 50, .cx = 75, .cy = -35,
                                       .stick_held = 1, .substick_held = 1};
        orre_touch_pad_set_state(fixture.touch, input, 0);
        PADRead(status);
        ok = ok && (int8_t)status[2] == -127 && status[3] == 50 && status[4] == 75 && (int8_t)status[5] == -35;
        orre_touch_pad_set_state(fixture.touch, (OrreTouchPadSnapshot){0}, 1);
        PADRead(status);
        ok = ok && !status[2] && !status[3] && status[4] == 20 && !status[5];

    }
    if (orre_runtime_active(&session.runtime) && !orre_runtime_unbind(&session.runtime)) ok = 0;
    orre_guest_window_close(&session.memory);
    orre_touch_pad_close(fixture.touch);
    return ok;
}

void menuNintendoWarningCtrl(void *window);
void menuNintendoWarningButton(void *window);

typedef struct { int queued, delivered; } WarningFixture;

static int warning_test_take(void *context) {
    WarningFixture *fixture = context;
    if (!fixture->queued) return 0;
    fixture->queued = 0;
    return 1;
}

static void warning_test_log(void *context, const char *message) {
    WarningFixture *fixture = context;
    if (strstr(message, "Aボタン")) ++fixture->delivered;
}
void GSgfxVideoSetLockFrameRate(uint32_t rate);
void fadeInit(void);
void fadeSet(uint16_t type, float time);
int8_t fadeCheck(_Bool wait);
void fadeDaemon(void);

int orre_xd_boot_warning_fade_selftest(void) {
    WarningFixture fixture = {0};
    const OrreXdBootHost host = {
        .context = &fixture, .diagnostic = warning_test_log, .take_warning_a = warning_test_take,
    };
    BootSession session = {.host = &host};
    const OrreDiscBoot synthetic = {.arena_low = 0x80500000, .arena_high = 0x81700000};
    int ok = orre_guest_window_open(&session.memory) && bind_retail_runtime(&session, &synthetic);
    if (ok) {
        unsigned char *window = orre_guest_mem1(&session.memory, 0x80501000, 0xc0);
        unsigned char *warning_sequence = orre_guest_mem1(&session.memory, 0x804ea9e8, 4);
        unsigned char *warning_timer = orre_guest_mem1(&session.memory, 0x804ea9e4, 4);
        unsigned char *vsync_rate = orre_guest_mem1(&session.memory, 0x804e6ba8 + 89, 1);
        unsigned char *fade_layer_slot = orre_guest_mem1(&session.memory, 0x804e1b10 + 7 * 4, 4);
        *vsync_rate = 60;
        GSgfxVideoSetLockFrameRate(29);
        // 警告の入力待ちに入り、1フレームを0.5秒として残り1秒を進める。
        window[1] = 2;
        orre_write_be32(warning_sequence, 2);
        orre_write_be32(warning_timer, UINT32_C(0x426c0000)); // 59.0f
        menuNintendoWarningCtrl(window);
        ok = orre_read_be32(warning_sequence) == 2;
        menuNintendoWarningCtrl(window);
        menuNintendoWarningButton(window);
        ok = ok && orre_read_be32(warning_sequence) == 3 && window[0xa4] == 1;
        if (ok) puts("ORRE_XD_START warning-timeout-ready");

        orre_write_be32(warning_sequence, 2);
        window[0xa4] = 0;
        fixture.queued = 1;
        menuNintendoWarningButton(window);
        ok = ok && window[0xa4] == 0 && fixture.queued && !fixture.delivered;
        session.runtime.xd_diagnostic_mode = 1;
        menuNintendoWarningButton(window);
        ok = ok && window[0xa4] == 1 && !fixture.queued && fixture.delivered == 1;
        window[0xa4] = 0;
        menuNintendoWarningButton(window);
        ok = ok && window[0xa4] == 0 && fixture.delivered == 1;
        if (ok) puts("ORRE_XD_START warning-tap-ready");

        fadeInit();
        fadeSet(2, 0.5f);
        fadeDaemon();
        ok = ok && fadeCheck(0) == 1;
        orre_write_be32(fade_layer_slot, 0x80502000);
        fadeDaemon();
        ok = ok && fadeCheck(0) == 0;
        if (ok) puts("ORRE_XD_START logo-fade-ready");
    }
    release(&session);
    return ok;
}

typedef struct {
    uint64_t ns, submit_ns;
    unsigned milestones, submitted;
    int16_t left, right, final_left;
    unsigned ring_index, ring_callbacks;
    int dsp_ready;
} AudioFixture;

static uint64_t audio_test_time(void *context) { return ((AudioFixture *)context)->ns; }

static void audio_test_milestone(void *context, OrreXdBootPhase step) {
    AudioFixture *fixture = context;
    const unsigned number = step;
    if (number >= ORRE_XD_AUDIO_AI_INIT && number <= ORRE_XD_AUDIO_NONZERO_PCM)
        fixture->milestones |= 1u << (number - ORRE_XD_AUDIO_AI_INIT);
}

static void audio_test_submit(void *context, const int16_t *samples, size_t frames) {
    AudioFixture *fixture = context;
    if (frames != 8 && frames != ORRE_AI_BLOCK) return;
    ++fixture->submitted;
    fixture->left = samples[0];
    fixture->right = samples[1];
    fixture->final_left = samples[2 * (frames - 1)];
    fixture->ns += fixture->submit_ns;
}

static void audio_test_mix_word(unsigned char *destination, int64_t sample) {
    const uint64_t bits = (uint64_t)sample;
    orre_write_be32(destination, (uint32_t)(bits >> 32));
    orre_write_be32(destination + 4, (uint32_t)bits);
}

static int audio_test_loud_mix(OrreRuntime *runtime, AudioFixture *fixture) {
    const uint32_t address = 0x80501000;
    unsigned char *pcm = orre_guest_mem1(runtime->window, address, ORRE_AI_BLOCK * 4);
    unsigned char *left = orre_guest_mem1(runtime->window, address + 0x400, ORRE_AI_BLOCK * 8);
    unsigned char *right = orre_guest_mem1(runtime->window, address + 0x1000, ORRE_AI_BLOCK * 8);
    if (!pcm || !left || !right) return 0;
    for (size_t i = 0; i < ORRE_AI_BLOCK; ++i) {
        const int sign = i & 1 ? -1 : 1;
        // Loud voices add in phase with a smaller effect return. The other channel retains headroom.
        audio_test_mix_word(left + i * 8, sign * (30000 + 21000 + 9000));
        audio_test_mix_word(right + i * 8, -sign * 30000);
    }
    orre_xd_musyx_output(pcm, left, right);
    AIInitDMA(address, ORRE_AI_BLOCK * 4);
    AIStartDMA();
    OrreAudioMetrics metrics;
    const int ok = orre_runtime_poll(runtime) == 1 &&
        fixture->left == 29203 && fixture->right == -14601 &&
        orre_ai_take_metrics(&metrics) && metrics.samples == ORRE_AI_BLOCK * 2 &&
        metrics.mix_peak == 60000 && metrics.mix_overrange_samples == ORRE_AI_BLOCK &&
        metrics.mix_blocks == 1 && metrics.mix_limited_blocks == 1 &&
        !metrics.mix_clipped_samples && !metrics.dma_rail_samples && metrics.peak == 29203;
    AIStopDMA();
    if (!ok) return 0;
    const OrreAudioMetrics levels = metrics;
    // 16 full-range effect returns can exceed an entire signed 32-bit accumulator.
    const int64_t wide = INT64_C(16) * INT32_MAX;
    audio_test_mix_word(left, wide);
    audio_test_mix_word(right, -wide);
    orre_xd_musyx_output(pcm, left, right);
    if (!orre_ai_take_metrics(&metrics) || metrics.mix_peak != (uint64_t)wide ||
        metrics.mix_overrange_samples != ORRE_AI_BLOCK + 1 || metrics.mix_clipped_samples ||
        orre_read_be32(pcm) != UINT32_C(0x720f8df1)) return 0;
    printf("ORRE_XD_AUDIO_MIX samples=%llu mix_peak=%llu overrange=%llu limited=%u/%u "
           "pcm_peak=%u clips=%llu dma_rail=%llu\n",
           (unsigned long long)levels.samples, (unsigned long long)levels.mix_peak,
           (unsigned long long)levels.mix_overrange_samples, levels.mix_limited_blocks, levels.mix_blocks,
           levels.peak, (unsigned long long)levels.mix_clipped_samples, (unsigned long long)levels.dma_rail_samples);
    return 1;
}

static int audio_test_smooth_limit(OrreRuntime *runtime) {
    unsigned char *pcm = orre_guest_mem1(runtime->window, 0x80503000, ORRE_AI_BLOCK * 4);
    unsigned char *left = orre_guest_mem1(runtime->window, 0x80503400, ORRE_AI_BLOCK * 8);
    unsigned char *right = orre_guest_mem1(runtime->window, 0x80503a00, ORRE_AI_BLOCK * 8);
    if (!pcm || !left || !right) return 0;
    for (size_t i = 0; i < ORRE_AI_BLOCK; ++i) {
        audio_test_mix_word(left + 8 * i, 31000);
        audio_test_mix_word(right + 8 * i, 16000);
    }
    OrreAudioMetrics report;
    // Let the envelope recover from the separate wide-accumulator fixture.
    orre_xd_musyx_output(pcm, left, right);
    if (!orre_ai_take_metrics(&report)) return 0;
    orre_xd_musyx_output(pcm, left, right);
    if (!orre_ai_take_metrics(&report) || report.mix_limited_blocks ||
        (orre_read_be32(pcm) >> 16) != 27628 ||
        orre_read_be32(pcm) != orre_read_be32(pcm + 4 * (ORRE_AI_BLOCK - 1))) return 0;
    audio_test_mix_word(left + 8 * 110, 60000);
    orre_xd_musyx_output(pcm, left, right);
    unsigned previous = orre_read_be32(pcm) & 0xffff;
    const unsigned start = previous;
    for (size_t i = 1; i < ORRE_AI_BLOCK; ++i) {
        const unsigned sample = orre_read_be32(pcm + 4 * i) & 0xffff;
        if (sample > previous + 150 || previous > sample + 150) return 0;
        previous = sample;
    }
    const unsigned middle = orre_read_be32(pcm + 4 * 110) & 0xffff;
    const int ok = orre_ai_take_metrics(&report) && report.mix_limited_blocks == 1 &&
        report.mix_overrange_samples == 1 && !report.mix_clipped_samples &&
        start > middle && previous > middle && orre_read_be32(pcm + 4 * 110) >> 16 <= 29204;
    if (ok) puts("ORRE_XD_AUDIO_SMOOTH_LIMIT fixed headroom and stereo envelope");
    return ok;
}

static int audio_test_mix_probe(OrreRuntime *runtime) {
    // Numbers are synthetic, in the guest's byte order. The same hooks run
    // when translated MusyX supplies a block from the installed title.
    const uint32_t address = 0x80503000;
    unsigned char *pcm = orre_guest_mem1(runtime->window, address, ORRE_AI_BLOCK * 4);
    unsigned char *left = orre_guest_mem1(runtime->window, address + 0x300, ORRE_AI_BLOCK * 8);
    unsigned char *right = orre_guest_mem1(runtime->window, address + 0x800, ORRE_AI_BLOCK * 8);
    unsigned char *voice = orre_guest_mem1(runtime->window, address + 0xd00, ORRE_AI_BLOCK * 20);
    unsigned char *aux = orre_guest_mem1(runtime->window, address + 0x1a00, ORRE_AI_BLOCK * 8);
    if (!pcm || !left || !right || !voice || !aux) return 0;
    memset(right, 0, ORRE_AI_BLOCK * 8);
    orre_xd_audio_move(22, 12);
    orre_xd_audio_fx_request(99, 17);
    orre_xd_audio_fx_fail(17, ORRE_FX_NO_SAMPLE);
    orre_xd_mix_probe_cue(UINT32_MAX, 99, 17);
    orre_xd_audio_fx_request(34, 57);
    for (unsigned block = 0; block < 3; ++block) {
        const uint32_t owner = block == 0 ? 11 : 12;
        if (!orre_xd_mix_probe_begin()) return 0;
        if (block == 1) {
            orre_xd_mix_probe_cry(34);
            orre_xd_mix_probe_cue(92, 34, 57);
        }
        for (unsigned i = 0; i < ORRE_AI_BLOCK; ++i) {
            const int dry = block == 0 ? 0 : (block == 1 && i < 32 ? 20000 : 0);
            const int wet = block == 1 && i == ORRE_AI_BLOCK - 1 ? -19000 : 0;
            audio_test_mix_word(left + i * 8, dry + wet);
            orre_write_be32(aux + i * 4, (uint32_t)wet);
            orre_write_be32(aux + (ORRE_AI_BLOCK + i) * 4, 0);
            orre_write_be32(voice + i * 20, (uint32_t)dry);
            orre_write_be32(voice + i * 20 + 4, 0);
            orre_write_be32(voice + i * 20 + 8, 128 + i);
            orre_write_be32(voice + i * 20 + 12, 65536);
            orre_write_be32(voice + i * 20 + 16, 1 |
                (block == 1 && i == 32 ? ORRE_MIX_LOOP | ORRE_MIX_END : 0));
        }
        orre_xd_mix_probe_voice(0, owner, 19, 0, 2, 300, 92, voice);
        orre_xd_mix_probe_aux(aux);
        orre_xd_musyx_output(pcm, left, right);
    }
    if (!orre_xd_mix_probe_begin()) return 0;
    orre_xd_musyx_output(pcm, left, right); // no voice contributed to the next block
    OrreAudioMetrics m;
    if (!orre_ai_take_metrics(&m) || m.mix_jump_count != 3 ||
        m.fx_requested != 2 || m.fx_failed != 1 || m.fx_played != 1 || m.fx_stopped != 1) return 0;
    const OrreMixJumpNote *steal = &m.mix_jumps[0], *loop = &m.mix_jumps[1], *wet = &m.mix_jumps[2];
    const unsigned full = (1u << ORRE_MIX_PROBE_POINTS) - 1;
    const int valid = steal->stage == ORRE_MIX_VOICE && steal->frame_offset == 0 &&
        steal->count == 1 && (steal->voices[0].flags & ORRE_MIX_STEAL) &&
        steal->voices[0].kind == 3 && steal->voices[0].sound == 34 && steal->voices[0].effect == 57 &&
        loop->stage == ORRE_MIX_VOICE && loop->frame_offset == 32 &&
        (loop->voices[0].flags & ORRE_MIX_LOOP) && (loop->voices[0].flags & ORRE_MIX_END) &&
        wet->stage == ORRE_MIX_AUX && wet->frame_offset == ORRE_AI_BLOCK - 1 &&
        wet->valid == full && wet->points[ORRE_MIX_AUX][8] == -19000 && wet->points[ORRE_MIX_AUX][16] == 0;
    if (!valid) return 0;
    puts("ORRE_XD_AUDIO_JUMP_PROBE loop/stop/steal/aux and 17-point boundary capture");
    return 1;
}

int orre_xd_test_scan_textured_xfb(OrreRuntime *runtime, void *xfb, uint16_t width, uint16_t height,
                                  OrreVideoPresent present, void *context) {
    OrreGuestWindow *memory = runtime->window;
    OrreDispatchState dispatch = {0};
    const uint32_t storage = 0x80540000;
    unsigned char *mode = orre_guest_mem1(memory, storage, 0x3c);
    void *queue = orre_guest_mem1(memory, storage + 0x40, 8);
    void *interrupt = orre_guest_mem1(memory, storage + 0x80, ORRE_CONTEXT_SIZE);
    void *current = orre_guest_mem1(memory, storage + 0x400, ORRE_CONTEXT_SIZE);
    OrreVideo *video = NULL;
    if (mode && queue && interrupt && current && orre_dispatch_bind(&dispatch, memory, NULL, 0, NULL))
        video = orre_video_bind(runtime, &dispatch, queue, interrupt, 0, present, context, NULL, 0);
    int scanned = 0;
    if (video) {
        orre_context_switch(runtime, storage + 0x400);
        memset(mode, 0, 0x3c);
        orre_write_be32(mode + 4, (uint32_t)width << 16 | height);
        orre_write_be32(mode + 8, (uint32_t)height << 16);
        orre_write_be32(mode + 0x0c, width);
        orre_write_be32(mode + 0x10, (uint32_t)height << 16);
        VIInit();
        VIConfigure(mode);
        VISetBlack(0);
        VISetNextFrameBuffer(xfb);
        VIFlush();
        // 時計が次のハードウェア時刻に届くまで数回待てる。試験中に寝過ごしても同じXFBを読む。
        for (int i = 0; i < 3 && VIGetCurrentFrameBuffer() != xfb; ++i)
            if (!orre_runtime_wait(runtime)) break;
        scanned = VIGetCurrentFrameBuffer() == xfb;
        scanned = orre_video_shutdown(video) && scanned;
    }
    return scanned;
}

typedef struct {
    AudioFixture *fixture;
    uint64_t end;
    int missed;
} AudioGpuWait;

static int audio_test_wait_gpu(void *context, uint64_t ns) {
    AudioGpuWait *wait = context;
    AudioFixture *fixture = wait->fixture;
    const uint64_t before = fixture->ns;
    fixture->ns += ns < wait->end - before ? ns : wait->end - before;
    const uint64_t second = fixture->ns / UINT64_C(1000000000);
    if (second != before / UINT64_C(1000000000) && fixture->submitted != second * 200) wait->missed = 1;
    return fixture->ns == wait->end;
}

static void audio_test_other_irq(void *value, int32_t result, uint32_t token) {
    (void)result;
    (void)token;
    ++*(unsigned *)value;
}

static int audio_test_during_render_wait(OrreRuntime *runtime, AudioFixture *fixture) {
    fixture->ns = fixture->submit_ns = fixture->submitted = 0;
    runtime->start_ns = runtime->last_ns = 0;
    unsigned pending_irq = 0;
    if (!orre_runtime_enqueue(runtime, audio_test_other_irq, &pending_irq, 0, 0)) return 0;
    AIInitDMA(0, ORRE_AI_BLOCK * 4);
    AIStartDMA();
    OrreAudioMetrics discarded, measured;
    if (!orre_ai_take_metrics(&discarded)) return 0;
    extern void orre_xd_audio_synth_callback(void);
    extern void orre_xd_audio_bgm_refill_wait(uint32_t);
    extern void orre_xd_audio_stream_backlog(uint32_t, uint32_t, uint32_t, uint32_t);
    orre_xd_audio_synth_callback();
    orre_xd_audio_bgm_refill_wait(320);
    orre_xd_audio_stream_backlog(320, 160, 1024, 32000);
    orre_sms_gx_set_audio_service(orre_runtime_service_render_audio, runtime);
    const int old = OSDisableInterrupts();
    const int masked = orre_sms_gx_service_audio() == 0 && fixture->submitted == 0;
    AudioGpuWait wait = {.fixture = fixture};
    const unsigned load_ms[] = {700, 900, 800, 850};
    for (unsigned i = 0; i < sizeof load_ms / sizeof load_ms[0]; ++i) {
        // The actual game submits most frame blocks from a masked GX completion callback.
        runtime->polling = 1;
        orre_sms_gx_set_audio_service(orre_runtime_service_frame_audio, runtime);
        wait.end = fixture->ns + load_ms[i] * UINT64_C(1000000);
        orre_sms_gx_wait_with_audio(audio_test_wait_gpu, &wait);
        if (!runtime->polling || runtime->interrupts || pending_irq) wait.missed = 1;
        // The game resumes between draws. The synthetic wait keeps advancing the same PCM clock.
        runtime->polling = 0;
        runtime->interrupts = old;
        orre_sms_gx_set_audio_service(orre_runtime_service_render_audio, runtime);
        wait.end += (1000 - load_ms[i]) * UINT64_C(1000000);
        orre_sms_gx_wait_with_audio(audio_test_wait_gpu, &wait);
        runtime->interrupts = 0;
    }
    runtime->polling = 1;
    orre_sms_gx_set_audio_service(orre_runtime_service_frame_audio, runtime);
    wait.end += UINT64_C(14000000000);
    orre_sms_gx_wait_with_audio(audio_test_wait_gpu, &wait);
    if (!runtime->polling || runtime->interrupts || pending_irq) wait.missed = 1;
    runtime->polling = 0;
    runtime->interrupts = old;
    orre_sms_gx_set_audio_service(NULL, NULL);
    AIStopDMA();
    const int ok = masked && !wait.missed && orre_ai_take_metrics(&measured) &&
        measured.dma_dispatches == 3600 && measured.dma_frames == 576000 &&
        measured.dma_max_gap_ticks == 202500 && measured.dma_rebases == 0 &&
        measured.synth_callbacks == 1 && measured.bgm_wait_checks == 1 &&
        measured.bgm_max_late_samples == 320 && measured.stream_checks == 1 &&
        measured.stream_max_gap == 320 && measured.stream_max_short == 160 &&
        measured.stream_max_short_ms == 5.0 && !measured.pcm_jumps &&
        fixture->submitted == 3600 && !pending_irq && runtime->pending == 1;
    if (orre_runtime_poll(runtime) != 1 || pending_irq != 1 || !ok) return 0;
    printf("ORRE_XD_AUDIO_RENDER_STALL 4s 700-900ms + 14s 200 DMA/s 32000 PCM frames/s\n");
    return 1;
}

enum { AUDIO_TEST_RING = 0x80505000, AUDIO_TEST_RING_BYTES = ORRE_AI_BLOCK * 4 };

static void audio_test_dsp_ready(void *context, int32_t result, uint32_t token) {
    (void)result;
    (void)token;
    ((AudioFixture *)context)->dsp_ready = 1;
}

// Model the fixed MusyX callback's four-slot order and DSP completion wait.
static void audio_test_ring_callback(void) {
    OrreRuntime *runtime = orre_runtime_current();
    AudioFixture *fixture = runtime->clock_context;
    fixture->ring_index = (fixture->ring_index + 1) % 4;
    AIInitDMA(AUDIO_TEST_RING + fixture->ring_index * AUDIO_TEST_RING_BYTES, AUDIO_TEST_RING_BYTES);
    const unsigned call = fixture->ring_callbacks++;
    if (!fixture->dsp_ready) {
        orre_xd_audio_synth_blocked(ORRE_AUDIO_SYNTH_DSP_PENDING);
        return;
    }
    if (call == 3) return; // A single callback and write are deliberately omitted.
    orre_xd_audio_synth_callback();
    unsigned char *left = orre_guest_mem1(runtime->window, 0x80506200, ORRE_AI_BLOCK * 8);
    unsigned char *right = orre_guest_mem1(runtime->window, 0x80506800, ORRE_AI_BLOCK * 8);
    unsigned char *destination = orre_guest_mem1(runtime->window, AUDIO_TEST_RING +
        ((fixture->ring_index + 2) % 4) * AUDIO_TEST_RING_BYTES, AUDIO_TEST_RING_BYTES);
    for (unsigned i = 0; i < ORRE_AI_BLOCK; ++i) {
        audio_test_mix_word(left + 8 * i, 1024 + 128 * call);
        audio_test_mix_word(right + 8 * i, -1024);
    }
    orre_xd_musyx_output(destination, left, right);
    fixture->dsp_ready = 0;
    runtime->dsp_resume = (OrreRuntimeEvent){.function=audio_test_dsp_ready,.context=fixture};
}

static int audio_test_during_ring_wait(OrreRuntime *runtime, AudioFixture *fixture) {
    const OrreFunctionEntry entry = {0x80003100, (OrreNativeFunction)audio_test_ring_callback, "audio_test_ring", "", "v"};
    OrreDispatchState dispatch = {0};
    if (!orre_dispatch_bind(&dispatch, runtime->window, &entry, 1, NULL) ||
        !orre_dispatch_claim_current(&dispatch)) return 0;
    unsigned char *ring = orre_guest_mem1(runtime->window, AUDIO_TEST_RING, 4 * AUDIO_TEST_RING_BYTES);
    memset(ring, 0, 4 * AUDIO_TEST_RING_BYTES);
    orre_xd_audio_musyx_ring(ring);
    AIRegisterDMACallback((void *)(uintptr_t)entry.address);
    fixture->ring_index = 1;
    fixture->dsp_ready = 1;
    fixture->ns = fixture->submit_ns = fixture->submitted = 0;
    runtime->start_ns = runtime->last_ns = 0;
    AIInitDMA(AUDIO_TEST_RING + AUDIO_TEST_RING_BYTES, AUDIO_TEST_RING_BYTES);
    AIStartDMA();
    unsigned other_irq = 0;
    int ok = orre_runtime_enqueue(runtime, audio_test_other_irq, &other_irq, 0, 0);
    runtime->polling = 1;
    runtime->interrupts = 0;
    const int fifo = orre_runtime_work_begin(runtime, ORRE_WORK_FIFO_REPLAY);
    int16_t last_good = 0;
    for (unsigned i = 0; i < 12; ++i) {
        fixture->ns = UINT64_C(5000000) * i;
        orre_runtime_service_frame_audio(runtime);
        ok = ok && fixture->submitted == i + 1 && fixture->dsp_ready && !other_irq;
        if (i == 5) last_good = fixture->final_left;
        if (i == 6) ok = ok && last_good > 0 && fixture->left == last_good && !fixture->final_left;
        if (i == 7) ok = ok && !fixture->left && fixture->final_left > 0;
    }
    orre_runtime_work_end(runtime, ORRE_WORK_FIFO_REPLAY, fifo);
    runtime->polling = 0;
    runtime->interrupts = 1;
    AIStopDMA();
    AIRegisterDMACallback(NULL);
    const int released = orre_dispatch_release_current(&dispatch);
    OrreAudioMetrics levels;
    ok = ok && orre_ai_take_metrics(&levels) && levels.dma_dispatches == 12 && levels.synth_callbacks == 11 &&
        levels.dma_synth_missed == 1 && levels.dma_stale == 1 && levels.dma_priming == 3 && levels.dma_fresh == 8;
    ok = orre_runtime_poll(runtime) == 1 && other_irq && released && ok;
    if (ok) puts("ORRE_XD_AUDIO_FRESH_DMA completion, one injected miss and no replay");
    return ok;
}

int orre_xd_boot_audio_selftest(void) {
    AudioFixture fixture = {.submit_ns = 2000};
    const OrreXdBootHost host = {.context = &fixture, .milestone = audio_test_milestone, .diagnostic_mode = 1};
    const OrreAudioOutput output = {.context = &fixture, .submit = audio_test_submit};
    BootSession session = {.host = &host};
    const OrreDiscBoot synthetic = {.arena_low = 0x80500000, .arena_high = 0x81700000};
    int ok = orre_guest_window_open(&session.memory) && bind_retail_runtime(&session, &synthetic);
    if (ok) {
        session.runtime.clock = audio_test_time;
        session.runtime.clock_context = &fixture;
        session.runtime.start_ns = session.runtime.last_ns = 0;
        ok = orre_ai_bind(&session.runtime, &output);
    }
    if (ok) {
        unsigned char *samples = orre_guest_mem1(&session.memory, 0x80501000, 32);
        AIInit(NULL);
        AIInitDMA(0x501000, 32);
        AIStartDMA();
        ok = orre_runtime_poll(&session.runtime) == 1 && fixture.submitted == 1 &&
            fixture.milestones == 3 && !fixture.left && !fixture.right;
        orre_write_be32(samples, UINT32_C(0x0100ff00));
        fixture.ns = 1000000;
        ok = orre_runtime_poll(&session.runtime) == 1 && ok && fixture.submitted == 2 &&
            fixture.milestones == 7 && fixture.left == 256 && fixture.right == -256;
        const int presenting = orre_runtime_work_begin(&session.runtime, ORRE_WORK_VIDEO_PRESENT);
        const int reading = orre_runtime_work_begin(&session.runtime, ORRE_WORK_DVD_READ);
        fixture.ns += 10000;
        orre_runtime_work_end(&session.runtime, ORRE_WORK_DVD_READ, reading);
        OrreAudioMetrics level, reset;
        ok = ok && orre_ai_take_metrics(&level) && level.samples == 32 && level.nonzero == 2 &&
            level.peak == 256 && level.squares == 2 * 256 * 256 &&
            level.window_ticks == 40986 && level.dma_dispatches == 2 && level.dma_frames == 16 &&
            level.dma_max_late_ticks == 30375 && level.dma_max_gap_ticks == 40500 &&
            level.dma_submit_ticks == 162 && level.dma_callback_ticks == 0 &&
            level.work.ticks[ORRE_WORK_VIDEO_PRESENT] == 405 && level.work.ticks[ORRE_WORK_DVD_READ] == 405;
        fixture.ns += 20000;
        orre_runtime_work_end(&session.runtime, ORRE_WORK_VIDEO_PRESENT, presenting);
        ok = ok && orre_ai_take_metrics(&reset) && !reset.samples && !reset.dma_dispatches &&
            !reset.dma_frames && !reset.dma_max_late_ticks && reset.window_ticks == 810 &&
            reset.work.ticks[ORRE_WORK_VIDEO_PRESENT] == 810 && !reset.work.ticks[ORRE_WORK_DVD_READ];
        // 1 msまでに到来した残りの3ブロックを、ホスト時計を進めずに再生できる。
        for (size_t count = 0; count < 3; ++count)
            ok = orre_runtime_poll(&session.runtime) == 1 && ok;
        ok = ok && fixture.submitted == 5 && orre_runtime_poll(&session.runtime) == 0;
        // 長い中断では1ブロック進め、経過中の転送をまとめて再生しない。
        fixture.ns = 100000000;
        ok = ok && orre_runtime_poll(&session.runtime) == 1 && fixture.submitted == 6 &&
            orre_runtime_poll(&session.runtime) == 0 && orre_ai_take_metrics(&level) &&
            level.samples == 64 && level.dma_rebases == 1 && level.dma_dispatches == 4 &&
            level.dma_frames == 32 && level.dma_max_late_ticks > 1620000;
        AIStopDMA();
        fixture.ns += 1000000;
        ok = ok && orre_runtime_poll(&session.runtime) == 0 && audio_test_loud_mix(&session.runtime, &fixture) &&
            audio_test_smooth_limit(&session.runtime) && audio_test_mix_probe(&session.runtime) &&
            audio_test_during_render_wait(&session.runtime, &fixture) &&
            audio_test_during_ring_wait(&session.runtime, &fixture);
    }
    release(&session);
    return ok;
}

void sndStreamARAMUpdate(uint32_t stream_id, uint32_t offset1, uint32_t length1, uint32_t offset2, uint32_t length2);

int orre_xd_boot_stream_selftest(void) {
    const OrreXdBootHost host = {0};
    BootSession session = {.host = &host};
    const OrreDiscBoot synthetic = {.arena_low = 0x80500000, .arena_high = 0x81700000};
    const uint32_t buffer_address = 0x80501000, stream_id = 7;
    enum { NextStream = 0x00, StreamID = 0x04, State = 0x0c, Type = 0x0d,
           LastPredictor = 0x0f, Buffer = 0x14, Voice = 0x4c, RecordSize = 0x68 };
    int ok = orre_guest_window_open(&session.memory) && bind_retail_runtime(&session, &synthetic);
    if (ok) {
        // 固定版GXXE01のstreamInfo先頭を自作レコードで用意する。長さ0で転送を伴わない予測値取得を通す。
        unsigned char *stream = orre_guest_mem1(&session.memory, 0x80457348, RecordSize);
        unsigned char *buffer = orre_guest_mem1(&session.memory, buffer_address, 4);
        ok = stream && buffer;
        if (ok) {
            orre_write_be32(stream + NextStream, UINT32_MAX);
            orre_write_be32(stream + StreamID, stream_id);
            orre_write_be32(stream + Buffer, buffer_address);
            orre_write_be32(stream + Voice, UINT32_MAX);
            stream[State] = 1;
            stream[Type] = 1;
            orre_write_be32(buffer, 0x57010203);
            sndStreamARAMUpdate(stream_id, 0, 0, 0, 0);
            ok = stream[LastPredictor] == 0x57;
            orre_write_be32(buffer, 0x61030201);
            sndStreamARAMUpdate(stream_id, 0, 0, 0, 0);
            ok = ok && stream[LastPredictor] == 0x61;
            stream[Type] = 0;
            orre_write_be32(stream + Buffer, 0);
            sndStreamARAMUpdate(stream_id, 0, 0, 0, 0);
            ok = ok && stream[LastPredictor] == 0x61;
        }
    }
    release(&session);
    return ok;
}

extern void test_halt_init(void) __asm__("__Z13GSgfxHaltInitv");
extern void test_init_game_fifo(void *, void *, uint32_t) __asm__("__Z20GSgfxGPUInitFifoBaseP15GSgfx_GCFifoObjPvm");
extern void test_send_layer(void *, void *) __asm__("__ZN10GSgfxLayer18SendFifoToRendererEP15_gsgfxLayerFifo");
extern void test_process_block(void *, void *, void *) __asm__("__Z20GSgfxGPUProcessBlockP15GSgfx_GCFifoObjPvS1_");
extern uint32_t test_build_xfb_copy(void *, void *) __asm__("__Z26GSgfxVideoBuildEFB2XFBCopyPvS_");
extern _Bool test_set_xfb_ready(void *) __asm__("__Z21GSgfxVideoSetXFBReadyPv");
extern void test_set_one_shot(void *) __asm__("__Z32GSgfxVideoSetOneShotPostCallbackPFvPvE");
extern void test_set_render_breakpoint(void *) __asm__("__Z29GSgfxGPUSetBreakpointCallbackPFvvE");
extern void test_perfbar_init(uint8_t) __asm__("__Z16GSgfxPerfbarInith");
extern void test_gpu_draw_sync(uint16_t) __asm__("_colo.game_pxdvs_GSAPI_GSgfxM_gpu._ZL20_gpuDrawSyncCallbackt");
void GSmaterialInit(void);
void orre_xd_GXInitFifoPtrs(void *object, void *read, void *write);
void orre_xd_GXSetGPFifo(void *object);
void *orre_xd_GXSetBreakPtCallback(void *callback);
void orre_xd_wgpipe_i8(uint8_t value);
extern const OrreFunctionEntry orre_retail_functions[];
extern const size_t orre_retail_function_count;

int orre_xd_boot_halt_copy_selftest(void) {
    static const struct { uint32_t src, dst; size_t size; } spans[] = {
        {0x802adcc8, 0x80000300, 116}, {0x802add3c, 0x80000400, 52}, {0x802add70, 0x80000600, 52},
    };
    const OrreXdBootHost host = {0};
    BootSession session = {.host = &host};
    OrreDispatchState dispatch;
    const OrreDiscBoot synthetic = {.arena_low = 0x80500000, .arena_high = 0x81700000};
    int ready = orre_guest_window_open(&session.memory) && bind_retail_runtime(&session, &synthetic) &&
        orre_dispatch_bind(&dispatch, &session.memory, orre_retail_functions, orre_retail_function_count, NULL) &&
        orre_dispatch_set_current(&dispatch);
    if (ready) {
        for (size_t i = 0; i < sizeof(spans) / sizeof(spans[0]); ++i)
            memset(orre_guest_mem1(&session.memory, spans[i].src, spans[i].size), (int)(0xa0 + i), spans[i].size);
        OSInit();
        test_halt_init();
        for (size_t i = 0; i < sizeof(spans) / sizeof(spans[0]); ++i)
            if (memcmp(orre_guest_mem1(&session.memory, spans[i].src, spans[i].size),
                       orre_guest_mem1(&session.memory, spans[i].dst, spans[i].size), spans[i].size)) ready = 0;
        if (!orre_dispatch_set_current(NULL)) ready = 0;
    }
    if (orre_runtime_active(&session.runtime) && !orre_runtime_unbind(&session.runtime)) ready = 0;
    orre_guest_window_close(&session.memory);
    return ready;
}

int orre_xd_boot_perf_sync_selftest(void) {
    unsigned checkpoint = 0;
    const OrreXdBootHost host = {.context = &checkpoint, .milestone = selftest_checkpoint};
    BootSession session = {.host = &host};
    OrreDispatchState dispatch;
    const OrreDiscBoot synthetic = {.arena_low = 0x80500000, .arena_high = 0x81700000};
    int ready = orre_guest_window_open(&session.memory) && bind_retail_runtime(&session, &synthetic) &&
        orre_dispatch_bind(&dispatch, &session.memory, orre_retail_functions, orre_retail_function_count, NULL) &&
        orre_dispatch_set_current(&dispatch);
    if (ready) {
        // 固定版の描画同期で原作が最後に受け取った16ビットのGPUトークン。
        const unsigned char *last_gpu_token = orre_guest_mem1(&session.memory, 0x804ebcfe, 2);
        OSInit();
        test_gpu_draw_sync(5);
        ready = last_gpu_token[0] == 0 && last_gpu_token[1] == 0;
        test_perfbar_init(1);
        test_gpu_draw_sync(0x107);
        ready = orre_dispatch_set_current(NULL) && ready && checkpoint == 139 &&
                last_gpu_token[0] == 1 && last_gpu_token[1] == 7;
    }
    release(&session);
    return ready;
}

int orre_xd_boot_material_selftest(void) {
    // 固定版のクラスヘッダーに対応する合成データ。先頭語は遅延初期化の関数ID。
    static const struct { uint32_t object, initializer; } classes[] = {
        {0x80418b50, 0x80245830}, {0x80418ea0, 0x80255eb8}, {0x803d4f78, 0x800ef33c},
    };
    const OrreXdBootHost host = {0};
    BootSession session = {.host = &host};
    OrreDispatchState dispatch;
    const OrreDiscBoot synthetic = {.arena_low = 0x80500000, .arena_high = 0x81700000};
    int ready = orre_guest_window_open(&session.memory) && bind_retail_runtime(&session, &synthetic) &&
        orre_dispatch_bind(&dispatch, &session.memory, orre_retail_functions, orre_retail_function_count, NULL) &&
        orre_dispatch_set_current(&dispatch);
    if (ready) {
        for (size_t i = 0; i < sizeof(classes) / sizeof(classes[0]); ++i)
            orre_write_be32(orre_guest_mem1(&session.memory, classes[i].object, 4), classes[i].initializer);
        OSInit();
        GSmaterialInit();
        const unsigned char *default_class = orre_guest_mem1(&session.memory, 0x804eba68, 4);
        ready = orre_dispatch_set_current(NULL) && orre_read_be32(default_class) == classes[2].object;
    }
    release(&session);
    return ready;
}

static void fifo_test_notify(void *context, int32_t result, uint32_t token) {
    if (result == 0 && token == 7) ++*(unsigned *)context;
}

static int copy_to_test_xfb(unsigned char *commands, void *fifo, void *buffer) {
    memset(commands, 0, 96);
    uint32_t length = test_build_xfb_copy(commands, buffer);
    if (!length || length > 96 || (length & 31)) return 0;
    test_process_block(fifo, commands, commands + length);
    return 1;
}

static int wait_for_test_xfb(OrreRuntime *runtime, const void *buffer) {
    const uint32_t retrace = VIGetRetraceCount();
    for (unsigned i = 0; i < 3; ++i) {
        if (!orre_runtime_wait(runtime)) return 0;
        if (VIGetCurrentFrameBuffer() == buffer && VIGetRetraceCount() != retrace) return 1;
    }
    return 0;
}

static void *video_from_worker(void *buffer) {
    test_set_one_shot((void *)(uintptr_t)0x802abf1c);  // _renderCopyEFB
    return wait_for_test_xfb(orre_runtime_current(), buffer) ? buffer : NULL;
}

static int video_worker_selftest(BootSession *session, void *buffer) {
    OrreGuestWindow *memory = &session->memory;
    const OrreFunctionEntry entry = {0x80003100, (OrreNativeFunction)video_from_worker, "video_from_worker", NULL, "pp"};
    OrreDispatchState dispatch = {0};
    if (!orre_dispatch_bind(&dispatch, memory, &entry, 1, NULL)) return 0;
    session->threads = orre_threads_bind(&session->runtime, &dispatch, orre_guest_mem1(memory, 0x80506800, 0x318),
        orre_guest_mem1(memory, 0x80506c00, ORRE_CONTEXT_SIZE), NULL, 0);
    if (!session->threads) return 0;
    if (!orre_renderer_memory_set_execution_check(orre_threads_has_execution, session->threads)) {
        shutdown_threads(session);
        return 0;
    }

    // 補助スレッドの再走査から、原作のXFBコピーとブレークポイントの完了通知を通す。
    test_set_render_breakpoint((void *)(uintptr_t)0x802abdb4);  // _renderBreakpointCallback
    void *thread = orre_guest_mem1(memory, 0x80507000, 0x318);
    void *stack = orre_guest_mem1(memory, 0x80509000, 0);
    void *result = orre_guest_mem1(memory, 0x80507400, 4);
    uint32_t expected;
    int ok = orre_guest_logical(memory, buffer, &expected) &&
        OSCreateThread(thread, (void *)(uintptr_t)entry.address, buffer, stack, 0x1000, 12, 0) &&
        OSResumeThread(thread) == 1 && OSJoinThread(thread, result) && orre_read_be32(result) == expected;
    shutdown_threads(session);
    if (ok) puts("ORRE_XD_START worker-video-ready");
    return ok;
}

static int video_handoff_selftest(BootSession *session) {
    OrreGuestWindow *memory = &session->memory;
    unsigned char *video = orre_guest_mem1(memory, 0x804e6ba8, 0xa8);
    unsigned char *commands = orre_guest_mem1(memory, 0x804e1b60, 96);
    void *fifo = orre_guest_mem1(memory, 0x804e1bc0, 128);
    void *buffers[] = {orre_guest_mem1(memory, 0x80600000, 640*480*2), orre_guest_mem1(memory, 0x80700000, 640*480*2)};
    // 固定版の映像状態に合成のNTSC 640×480モードと2つのXFBを設定する。
    orre_write_be32(video+4, 0x028001e0);
    orre_write_be32(video+8, 0x01e00000);
    orre_write_be32(video+0x0c, 0x00000280);
    orre_write_be32(video+0x10, 0x01e00000);
    orre_write_be32(video+0x3c, 1);
    orre_write_be32(video+0x40, 0x80600000);
    orre_write_be32(video+0x44, 3);
    orre_write_be32(video+0x48, 0x80700000);
    orre_write_be32(video+0x54, 0x804e6be4);
    video[0x58] = 2;
    video[0x59] = 60;
    orre_write_be32(video+0x98, 0x3f800000);  // 縦拡大率1.0
    orre_write_be32(video+0xa0, 0x00ffffff);

    OrreDispatchState *dispatch = orre_xd_fifo_sdk_game_dispatch();
    session->video = orre_video_bind(&session->runtime, dispatch,
        orre_guest_mem1(memory, 0x80506000, 8), orre_guest_mem1(memory, 0x80506040, ORRE_CONTEXT_SIZE),
        0, session->host->present, session->host->context, NULL, 0);
    if (!session->video) return 0;
    orre_context_switch(&session->runtime, 0x80506400);
    VIInit();
    VIConfigure(video);
    VISetNextFrameBuffer(buffers[0]);
    VISetPreRetraceCallback((void *)(uintptr_t)0x802af798);
    VISetPostRetraceCallback((void *)(uintptr_t)0x802af65c);
    VISetBlack(1);
    VIFlush();

    // BPのTEV設定と、範囲外・正常なテクスチャアドレスを実際のコマンド解釈で確認する。
    orre_sms_gx_diagnostics_enable(1);
    extern unsigned int GXPC_FifoRun(const void *, unsigned int);
    const unsigned char diagnostic_bp[] = {
        0x61, 0xc0, 0, 0, 0,
        0x61, 0x94, 0x10, 0, 0, // 0x02000000、ゲスト領域外
        0x61, 0x94, 0x02, 0x88, 0, // 0x00510000、ゲスト領域内
    };
    const int stage = orre_sms_gx_begin_stage(ORRE_RENDER_FIFO);
    const unsigned used = GXPC_FifoRun(diagnostic_bp, sizeof diagnostic_bp);
    orre_sms_gx_end_stage(stage);
    if (used != sizeof diagnostic_bp) return 0;
    OrreXdRenderSummary diagnostic;
    if (!orre_sms_gx_diagnostics_take(NULL, &diagnostic) || diagnostic.frames ||
        !diagnostic.time_ns[ORRE_RENDER_FIFO] ||
        diagnostic.tev_writes != 1 || diagnostic.texture_loads != 2 ||
        diagnostic.texture_unmapped != 1 || diagnostic.last_texture_physical != 0x00510000) return 0;
    puts("ORRE_XD_START texture-tev-diagnostics-ready");

    // 黒を表示してから、別の合成色を交互に2つのXFBへ載せる。
    orre_write_be32(video+0x9c, 0x000000ff);
    if (!copy_to_test_xfb(commands, fifo, buffers[0])) return 0;
    orre_write_be32(video+0x9c, 0x60a030ff);
    if (!copy_to_test_xfb(commands, fifo, buffers[0])) return 0;
    VISetBlack(0);
    VIFlush();
    if (!wait_for_test_xfb(&session->runtime, buffers[0])) return 0;
    for (unsigned i = 0; i < 3; ++i) {
        orre_write_be32(video+0x9c, i % 2 ? 0x60a030ff : 0xb04080ff);
        void *next = buffers[(i+1) % 2];
        if (!copy_to_test_xfb(commands, fifo, next) || !test_set_xfb_ready(next) ||
            !wait_for_test_xfb(&session->runtime, next)) return 0;
    }
    return video_worker_selftest(session, buffers[0]);
}

static void *frame_fifo_selftest(void *argument) {
    BootSession *session = argument;
    OrreGuestWindow *memory = &session->memory;
    OrreXdFifo *fifo = session->fifo;
    unsigned char *ring = orre_guest_mem1(memory, 0x80500000, 1024);
    unsigned char *pass = orre_guest_mem1(memory, 0x80500500, 0xc4);
    void *layer = orre_guest_mem1(memory, 0x80502000, 6676);
    unsigned char *xfb = orre_guest_mem1(memory, 0x804e1b60, 96);
    void *xfb_fifo = orre_guest_mem1(memory, 0x804e1bc0, 128);
    OrreXdFifoInfo status;
    OSInit();
    // 描画状態とレイヤーの記述子を合成し、原作の送信・読み取り完了経路を実行する。
    orre_write_be32(orre_guest_mem1(memory, 0x804ebc98, 4), 0x80504000);
    orre_write_be32(pass, 0x80500000);
    orre_write_be32(pass+4, 1024);
    orre_write_be32(pass+0x88, 0x80500000);
    void *layer_fifo = pass+8;
    test_init_game_fifo(layer_fifo, ring, 1024);
    if (!orre_xd_fifo_pointers(fifo, layer_fifo, ring, ring) || !orre_xd_fifo_cpu(fifo, layer_fifo))
        return NULL;
    // 固定版のGPUブレークポイント処理。GPの別記述子から元FIFOへ読取位置を戻す。
    orre_xd_GXSetBreakPtCallback((void *)(uintptr_t)0x802afd1c);
    if (orre_xd_fifo_pointers(fifo, layer_fifo, ring, ring+1024)) return NULL;
    for (unsigned i=0; i<32; ++i) orre_xd_wgpipe_i8(0);
    if (orre_xd_fifo_pointers(fifo, layer_fifo, ring, ring)) return NULL;
    test_send_layer(layer, pass);
    if (!orre_xd_fifo_info(fifo, layer_fifo, &status) || status.count || status.write!=0x80500000)
        return NULL;
    puts("ORRE_XD_START fifo-empty-layer-ready");
    for (unsigned round=0; round<3; ++round) {
        unsigned offset = round==1 ? 992 : 0;
        unsigned length = round==1 ? 64 : 32;
        unsigned end = (offset+length)%1024;
        if (!orre_xd_fifo_pointers(fifo, layer_fifo, ring+offset, ring+offset)) return NULL;
        for (unsigned i=0; i<length; ++i) orre_xd_wgpipe_i8(0);
        if (!orre_xd_fifo_flush(fifo)) return NULL;
        test_process_block(layer_fifo, ring+offset, ring+end);
        if (!orre_xd_fifo_info(fifo, layer_fifo, &status) || status.count ||
            status.read!=0x80500000+end || status.write!=status.read) return NULL;
        test_process_block(xfb_fifo, xfb, xfb+96);
        if (!orre_xd_fifo_info(fifo, xfb_fifo, &status) || status.count || status.read!=0x804e1bc0 ||
            status.write!=status.read || session->runtime.pending) return NULL;
        printf("ORRE_XD_START fifo-frame-cycle %u\n", round+1);
    }
    puts("ORRE_XD_START frame-fifo-batch-ready");

    // レイヤーの作り直しで、解放済みリングの途中に新しい記述子とリングが置かれる場合。
    // 原作のGP転送で作った別記述子も、同じリングの解放に合わせて破棄する。
    if (!orre_xd_fifo_pointers(fifo, layer_fifo, ring, ring) ||
        orre_xd_fifo_release_layer_ring(fifo, ring)) return NULL;
    test_process_block(layer_fifo, ring, ring);
    void *old_gp = orre_xd_fifo_bound(fifo, 1);
    if (!old_gp || !orre_xd_fifo_info(fifo, old_gp, &status) || !status.gpu ||
        status.base!=0x80500000 || status.count || session->runtime.pending ||
        !orre_xd_fifo_cpu(fifo, NULL)) return NULL;
    void *reused_fifo = ring+128;
    unsigned char *reused_ring = ring+256;
    // 解放前は上書きしない。新しい記述子をリングの外に用意して、重複した登録が拒否されることを確認。
    void *separate_fifo = orre_guest_mem1(memory, 0x80500600, 128);
    test_init_game_fifo(separate_fifo, reused_ring, 256);
    if (orre_xd_fifo_pointers(fifo, separate_fifo, reused_ring, reused_ring)) return NULL;
    orre_xd_before_layer_fifo_free(ring);
    if (orre_xd_fifo_bound(fifo, 1) || orre_xd_fifo_info(fifo, old_gp, &status) ||
        orre_xd_fifo_info(fifo, layer_fifo, &status) ||
        !orre_xd_fifo_info(fifo, xfb_fifo, &status)) return NULL;
    test_init_game_fifo(reused_fifo, reused_ring, 256);
    orre_xd_GXInitFifoPtrs(reused_fifo, reused_ring, reused_ring);
    if (!orre_xd_fifo_cpu(fifo, reused_fifo)) return NULL;
    for (unsigned i=0; i<32; ++i) orre_xd_wgpipe_i8(0);
    if (!orre_xd_fifo_flush(fifo)) return NULL;
    test_process_block(reused_fifo, reused_ring, reused_ring+32);
    if (!orre_xd_fifo_info(fifo, reused_fifo, &status) || status.count ||
        status.read!=0x80500120 || status.write!=status.read ||
        !orre_xd_fifo_cpu(fifo, NULL)) return NULL;
    orre_xd_before_layer_fifo_free(reused_ring);
    puts("ORRE_XD_START layer-fifo-reuse-ready");
    return video_handoff_selftest(session) ? session : NULL;
}

int orre_xd_boot_fifo_selftest(const OrreXdBootHost *host, int reject_active) {
    BootSession session = {.host = host};
    const OrreDiscBoot synthetic = {.arena_low = 0x80500000, .arena_high = 0x81700000};
    int ready = 0;
    if (!orre_guest_window_open(&session.memory) || !bind_retail_runtime(&session, &synthetic)) goto done;
    session.owns_memory = orre_renderer_memory_acquire(&session.memory);
    if (!session.owns_memory) goto done;
    session.renderer = host->start_renderer(host->context);
    if (!session.renderer) goto done;
    session.fifo = orre_xd_fifo_open(&session.runtime);
    if (!session.fifo) goto done;
    void *init = orre_guest_mem1(&session.memory, 0x8043ea80, 128);
    session.sdk = orre_xd_fifo_sdk_bind_game(session.fifo, init, orre_retail_functions, orre_retail_function_count, NULL);
    if (!session.sdk) goto done;

    unsigned char *commands = orre_guest_mem1(&session.memory, 0x804e1b60, 96);
    void *xfb = orre_guest_mem1(&session.memory, 0x804e1bc0, 128);
    void *alternate = orre_guest_mem1(&session.memory, 0x804e1d00, 128);
    unsigned char *layer = orre_guest_mem1(&session.memory, 0x80500000, 1024);
    void *layerFIFO = orre_guest_mem1(&session.memory, 0x80500400, 128);
    OrreXdFifoInfo before, after;
    unsigned notified = 0;
    memset(commands, 0, 96); // GXのNOPを96バイト。実ディスクのコマンドを使わない。
    test_init_game_fifo(xfb, commands, 0x10000);
    orre_xd_GXInitFifoPtrs(xfb, commands, commands);
    if (!orre_xd_fifo_info(session.fifo, xfb, &before) || before.size!=0x10000 || before.count ||
        orre_xd_fifo_cpu(session.fifo, xfb)) goto done;
    if (reject_active == 3) {
        extern void orre_xd_test_renderer_failure(void);
        orre_sms_gx_diagnostics_set_fatal(orre_xd_report_renderer_fatal);
        orre_xd_test_renderer_failure();
        goto done;
    }
    if (reject_active) {
        if (reject_active == 1 && !orre_xd_fifo_gpu(session.fifo, xfb)) goto done;
        orre_xd_GXInitFifoPtrs(xfb, commands + 1, commands + 1);
        goto done;
    }
    if (host->diagnostic_mode) {
        orre_xd_GXInitFifoPtrs(xfb, commands + 1, commands + 1);
        for (unsigned i = 0; i < 11; ++i) orre_xd_GXInitFifoLimits(xfb, 33, 32);
        if (session.runtime.xd_diagnostic_faults != 10 ||
            !orre_xd_fifo_info(session.fifo, xfb, &after) ||
            after.read != before.read || after.write != before.write ||
            after.count != before.count || after.high != before.high || after.low != before.low)
            goto done;
        puts("ORRE_XD_START fifo-diagnostics-preserved");
    }
    test_init_game_fifo(alternate, commands, 0x10000);
    if (orre_xd_fifo_pointers(session.fifo, alternate, commands, commands+128)) goto done;
    orre_xd_GXInitFifoPtrs(alternate, commands, commands+96);
    if (!orre_xd_fifo_breakpoint(session.fifo, commands+96, fifo_test_notify, &notified, 7)) goto done;
    orre_xd_GXSetGPFifo(alternate);
    if (!orre_xd_fifo_info(session.fifo, alternate, &after) || after.count || after.read!=0x804e1bc0 ||
        orre_runtime_poll(&session.runtime)!=1 || notified!=1 ||
        !orre_xd_fifo_info(session.fifo, xfb, &after) || before.size!=after.size || before.count!=after.count)
        goto done;
    if (!orre_xd_fifo_cancel_breakpoint(session.fifo)) goto done;
    test_init_game_fifo(layerFIFO, layer, 1024);
    orre_xd_GXInitFifoPtrs(layerFIFO, layer+992, layer+32);
    ready = orre_xd_fifo_info(session.fifo, layerFIFO, &after) && after.count==64 && after.size==1024;
    if (ready) {
        void *returned = NULL;
        // 最初の試験と同じリングを、次の試験のレイヤー記述子に移す。
        ready = orre_xd_fifo_init(session.fifo, layerFIFO, layer+0x1000, 1024) &&
            orre_guest_stack_call(&session.memory, frame_fifo_selftest, &session, &returned, NULL, 0) &&
            returned == &session;
    }
done:
    release(&session);
    return ready;
}

typedef struct {
    BootSession *session;
    int (*hold)(void *);
    void (*resume)(void *);
    void *object;
    unsigned char *ring;
    unsigned breakpoints, pcm, draw_syncs;
    int valid;
} FifoWaitFixture;

static FifoWaitFixture *fifo_wait_fixture;

static void fifo_wait_pcm(void *context, const int16_t *samples, size_t frames) {
    (void)samples;
    FifoWaitFixture *fixture = context;
    const OrreRuntime *runtime = &fixture->session->runtime;
    fixture->valid &= frames == ORRE_AI_BLOCK && runtime->polling &&
        !runtime->interrupts && fixture->breakpoints == 1 && !fixture->draw_syncs;
    if (++fixture->pcm >= 2) fixture->resume(fixture->session->host->context);
}

static void fifo_wait_token(uint16_t token) {
    FifoWaitFixture *fixture = fifo_wait_fixture;
    fixture->valid &= token == 0x107 + fixture->draw_syncs && fixture->pcm >= 2;
    ++fixture->draw_syncs;
}

static void fifo_wait_breakpoint(void) {
    FifoWaitFixture *fixture = fifo_wait_fixture;
    OrreRuntime *runtime = &fixture->session->runtime;
    fixture->valid &= runtime->polling && !runtime->interrupts;
    if (++fixture->breakpoints != 1) return;
    if (!fixture->hold(fixture->session->host->context)) {
        fixture->valid = 0;
        return;
    }
    AIInitDMA(0, ORRE_AI_BLOCK * 4);
    AIStartDMA();
    // Submit the second block from the original breakpoint callback, with interrupts masked.
    test_process_block(fixture->object, fixture->ring + 32, fixture->ring + 64);
    AIStopDMA();
    fixture->valid &= runtime->polling && !runtime->interrupts && fixture->draw_syncs == 2;
}

static void *fifo_wait_on_guest_stack(void *context) {
    FifoWaitFixture *fixture = context;
    BootSession *session = fixture->session;
    OrreRuntime *runtime = &session->runtime;
    OSInit();
    orre_write_be32(orre_guest_mem1(&session->memory, 0x804ebc98, 4), 0x80504000);
    test_init_game_fifo(fixture->object, fixture->ring, 1024);
    orre_xd_GXInitFifoPtrs(fixture->object, fixture->ring, fixture->ring + 64);
    orre_xd_GXSetBreakPtCallback((void *)(uintptr_t)0x802afd1c);
    test_set_render_breakpoint((void *)(uintptr_t)0x817e1000);
    orre_sms_GXSetDrawSyncCallback(fifo_wait_token);
    test_process_block(fixture->object, fixture->ring, fixture->ring + 32);
    const int valid = fixture->valid && !runtime->polling && runtime->interrupts &&
        fixture->breakpoints == 1 && runtime->pending == 1 &&
        orre_runtime_poll(runtime) == 1 && fixture->breakpoints == 2 && !runtime->pending;
    orre_sms_GXSetDrawSyncCallback(NULL);
    return valid && fixture->valid ? fixture : NULL;
}

int orre_xd_boot_fifo_wait_selftest(const OrreXdBootHost *host, int (*hold)(void *), void (*resume)(void *)) {
    BootSession session = {.host = host};
    const OrreDiscBoot synthetic = {.arena_low = 0x80500000, .arena_high = 0x81700000};
    FifoWaitFixture fixture = {.session = &session, .hold = hold, .resume = resume, .valid = 1};
    const OrreAudioOutput output = {.context = &fixture, .submit = fifo_wait_pcm};
    OrreFunctionEntry functions[2] = {{0}, {0x817e1000, fifo_wait_breakpoint, "FIFO wait test", "", "v"}};
    for (size_t i = 0; i < orre_retail_function_count; ++i) {
        if (orre_retail_functions[i].address == 0x802afd1c) {
            functions[0] = orre_retail_functions[i];
            break;
        }
    }
    int ready = 0;
    if (!functions[0].native || !orre_guest_window_open(&session.memory) ||
        !bind_retail_runtime(&session, &synthetic)) goto done;
    session.owns_memory = orre_renderer_memory_acquire(&session.memory);
    if (!session.owns_memory) goto done;
    session.renderer = host->start_renderer(host->context);
    if (!session.renderer) goto done;
    session.fifo = orre_xd_fifo_open(&session.runtime);
    if (!session.fifo) goto done;
    session.sdk = orre_xd_fifo_sdk_bind_game(session.fifo, orre_guest_mem1(&session.memory, 0x8043ea80, 128),
                                             functions, sizeof functions / sizeof functions[0], NULL);
    if (!session.sdk || !orre_ai_bind(&session.runtime, &output)) goto done;
    fixture.object = orre_guest_mem1(&session.memory, 0x80500500, 128);
    fixture.ring = orre_guest_mem1(&session.memory, 0x80500000, 1024);
    memset(fixture.ring, 0, 64);
    fixture.ring[32] = 0x61;
    orre_write_be32(fixture.ring + 33, 0x48000107); // BP_PE_TOKEN_INT
    fixture.ring[37] = 0x61;
    orre_write_be32(fixture.ring + 38, 0x48000108);
    orre_sms_gx_diagnostics_enable(1);
    fifo_wait_fixture = &fixture;
    void *returned = NULL;
    ready = orre_guest_stack_call(&session.memory, fifo_wait_on_guest_stack, &fixture, &returned, NULL, 0) &&
        returned == &fixture;
    fifo_wait_fixture = NULL;
    OrreXdRenderSummary sync;
    ready = ready && orre_sms_gx_diagnostics_take(NULL, &sync) &&
        sync.events[ORRE_FIFO_SYNC_TOKENS] == 2 && sync.events[ORRE_FIFO_SYNC_WAITS] == 1;
done:
    release(&session);
    return ready;
}
#endif

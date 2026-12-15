#ifndef ORRE_RUNTIME_CORE_H
#define ORRE_RUNTIME_CORE_H
#include "disc_reader.h"
#include "guest_access.h"
#include "xd_battle_random.h"
#include "xd_field_save.h"
#include "xd_japanese.h"
#define ORRE_EVENT_LIMIT 128
#define ORRE_SOURCE_LIMIT 4
typedef uint64_t (*OrreClockNanoseconds)(void *context);
typedef void (*OrreWaitNanoseconds)(void *context,uint64_t nanoseconds);
typedef struct {
    void *context;
    uint64_t (*deadline)(void *context); /* 有効な予定がない場合はUINT64_MAX */
    size_t (*dispatch)(void *context,uint64_t ticks);
} OrreRuntimeSource;
typedef void (*OrreEventFunction)(void *context, int32_t result, uint32_t token);
typedef struct {
    OrreEventFunction function;
    void *context;
    int32_t result;
    uint32_t token;
    uint64_t queued_at;
    int completion;
} OrreRuntimeEvent;
typedef struct { uint32_t mode, code; int force_menu; } OrreResetRequest;
typedef struct {
    uint16_t first_page[4], end_page[4];
    uint16_t protection, irq_enable;
    int initialized;
} OrreGc6e01Mi;
typedef struct {
    uint32_t vsync, previous_vsync, retrace, console_step;
    uint32_t whole_retraces;
    unsigned time_generation, whole_generation;
    double game_retraces;
    float carry, measured_length, frame_length;
    int fps, between_retraces;
    int fast_forward_held, fast_forward_latched;
} OrreXdFrameTiming;
typedef enum {
    ORRE_WORK_FIFO_REPLAY, ORRE_WORK_DVD_READ, ORRE_WORK_VIDEO_PRESENT, ORRE_WORK_RENDER_PRE_UPDATE, ORRE_WORK_ARAM_COPY, ORRE_WORK_FX_LOAD, ORRE_WORK_COUNT
} OrreWorkKind;
typedef struct {
    uint64_t ticks[ORRE_WORK_COUNT], max_arq_delay_ticks;
    uint32_t aram_copies, arq_completions;
} OrreWorkMetrics;
typedef struct {
    OrreGuestWindow *window;
    uint64_t generation, start_ns, last_ns;
    OrreClockNanoseconds clock;
    void *clock_context;
    OrreRuntimeEvent events[ORRE_EVENT_LIMIT];
    size_t head, pending, dependents;
    int interrupts, polling, audio_dispatching, initialized, sound_mode, progressive_mode;
    uint32_t heap_log_failures;
    void (*xd_startup_checkpoint)(void *context, uint32_t step);
    void (*xd_startup_diagnostic)(void *context, const char *message);
    void (*xd_startup_call_failure)(void *context, const char *message);
    void *xd_startup_context;
    OrreXdJapanese *xd_japanese;
    const OrreXdFieldSave *xd_field_save;
    unsigned xd_field_phase;
    int xd_diagnostic_mode;
    unsigned xd_diagnostic_faults;
    uint32_t xd_text_reported[2][24];
    unsigned xd_trainer_encounter;
    struct {
        unsigned row, key;
        const void *hero_name, *disc_name, *bank_name;
    } xd_trainers[8];
    struct {
        const void *selected;
        unsigned parent, code, row, key, length, drawn;
        uint32_t input_address, disc_address, selected_address;
        char input_hex[33], selected_hex[33];
        int reported, has_kana;
    } xd_trainer_draw[2];
    int (*xd_take_warning_a)(void *context);
    uint64_t xd_resume_extra_ticks;
    uint32_t xd_resume_retraces, xd_resume_waits;
    unsigned xd_resume_clock_generation;
    int xd_resume_clock_fast;
    int (*xd_resume_fast)(void *context);
    unsigned (*xd_frame_lifecycle)(void *context); /* odd: background, even: foreground */
    uint32_t battle_seed;
    int battle_seed_active;
    OrreBattleRandomDraw battle_random_draw;
    void *battle_random_context;
    OrreXdFrameTiming xd_frame;
    uint32_t aram_chunk_size;
    int aram_initialized, aram_queue_initialized;
    void *xd_gs_threads;
    uint32_t rel_stack;
    unsigned rel_depth;
    void *pad_context;
    void (*pad_sample)(void *context);
    void (*pad_latched)(void *context);
    void (*pad_dispose)(void *context);
    OrreRuntimeSource serial;
    void (*serial_dispose)(void *context);
    uint32_t (*serial_probe)(void *context, unsigned channel);
    void (*serial_retrace)(void *context, uint64_t now, uint64_t period, unsigned tv_format);
    uint32_t dsp_task, dsp_generation;
    OrreRuntimeEvent dsp_resume;
    int dsp_initialized, dsp_receiving_list, dsp_mixing;
    uint32_t shadow_side_table, shadow_side_size;
    uint32_t reset_head, reset_code;
    int reset_button, reset_stage;
    OrreResetRequest reset_request;
    uint32_t error_handlers[17], variadic_error_handlers;
    OrreRuntimeSource audio;
    void (*audio_dispose)(void *context);
    void (*safepoint)(void *context);
    void *safepoint_context;
    OrreRuntimeSource sources[ORRE_SOURCE_LIMIT];
    size_t source_count;
    OrreWaitNanoseconds wait;
    void *wait_context;
    OrreWorkMetrics work_metrics;
    uint64_t work_started[ORRE_WORK_COUNT], work_ended[ORRE_WORK_COUNT];
    OrreGc6e01Mi gc6e01_mi;
    uint32_t gc6e01_stack_trace;
    int gc6e01_decrementer_installed;
} OrreRuntime;
/* 同時実行は一つ。協調OSスレッドの実行権はos_threads側で制御する。
 * clock/contextとwindowはunbindまで保持する。callbackはpollを呼んだスタック上で動く。 */
int orre_runtime_bind(OrreRuntime *runtime, OrreGuestWindow *window, const OrreDiscBoot *boot,
                      OrreClockNanoseconds clock, void *context);
int orre_runtime_active(const OrreRuntime *runtime);
int orre_runtime_unbind(OrreRuntime *runtime);
int orre_runtime_enqueue(OrreRuntime *runtime, OrreEventFunction function, void *context, int32_t result, uint32_t token);
int orre_runtime_enqueue_first(OrreRuntime *runtime, OrreEventFunction function, void *context, int32_t result, uint32_t token);
/* Console async completions can be serviced by a GC6E01 busy wait with IRQs masked. */
int orre_runtime_enqueue_completion(OrreRuntime *runtime, OrreEventFunction function, void *context,
                                    int32_t result, uint32_t token, int first);
size_t orre_runtime_poll_completions(OrreRuntime *runtime);
size_t orre_runtime_poll(OrreRuntime *runtime);
/* 原作実行権内のGX処理からAIだけを進め、次の確認までのnsを返す。0は無効。 */
uint64_t orre_runtime_service_render_audio(void *runtime);
uint64_t orre_runtime_service_frame_audio(void *runtime);
size_t orre_runtime_remove_events(OrreRuntime *runtime, OrreEventFunction function, void *context);
int orre_runtime_clear_events(OrreRuntime *runtime);
OrreRuntime *orre_runtime_current(void);
void orre_xd_startup_checkpoint(uint32_t step);
void orre_xd_startup_diagnostic(const char *message);
void orre_xd_startup_call_failure(const char *message);
int orre_xd_diagnostics_enabled(void);
unsigned orre_xd_reserve_fault_log(void);
uint32_t orre_xd_warning_buttons(uint32_t buttons);
void orre_xd_pad_latched(uint32_t pad);
uint64_t orre_host_monotonic_ns(void *context);
void orre_host_wait_ns(void *context,uint64_t nanoseconds);
uint64_t orre_runtime_ticks(OrreRuntime *runtime);
int orre_xd_resume_fast_active(void);
uint64_t orre_xd_resume_clock_ticks(void);
uint64_t orre_xd_resume_clock_events(void);
/* 稼働中の原作実行権を持つスレッドでだけ呼ぶ。各区分の経過時間は重複しうる。 */
int orre_runtime_work_begin(OrreRuntime *runtime, OrreWorkKind kind);
void orre_runtime_work_end(OrreRuntime *runtime, OrreWorkKind kind, int started);
void orre_runtime_work_take(OrreRuntime *runtime, uint64_t now, OrreWorkMetrics *metrics);
int orre_xd_render_pre_update_begin(void);
void orre_xd_render_pre_update_end(int started);
int orre_runtime_add_source(OrreRuntime *runtime,const OrreRuntimeSource *source);
int orre_runtime_remove_source(OrreRuntime *runtime,void *context);
int orre_runtime_set_wait(OrreRuntime *runtime,OrreWaitNanoseconds wait,void *context);
/* 待機中の実行スレッドだけが呼ぶ。通知処理中の再入を拒否し、予定がなければ0。 */
int orre_runtime_wait(OrreRuntime *runtime);
void OSInit(void);
int64_t OSGetTime(void);
uint32_t OSGetTick(void);
int32_t OSDisableInterrupts(void);
int32_t OSEnableInterrupts(void);
int32_t OSRestoreInterrupts(int32_t level);
/* GC6E01の起動時に使う読み書き許可の2呼び出しのみ。32ビットのアドレス語を受け取る。 */
void OSProtectRange(uint32_t channel, uint32_t address, uint32_t length, uint32_t control);
void __OSReschedule(void);
void *OSGetArenaLo(void);
void *OSGetArenaHi(void);
void OSSetArenaLo(void *pointer);
void OSSetArenaHi(void *pointer);
void *OSAllocFromArenaLo(uint32_t size, uint32_t alignment);
void *OSAllocFromArenaHi(uint32_t size, uint32_t alignment);
uint32_t OSGetPhysicalMemSize(void);
uint32_t OSGetConsoleSimulatedMemSize(void);
uint32_t OSGetConsoleType(void);
uint32_t OSGetLanguage(void);
uint16_t OSGetFontEncode(void);
uint32_t OSGetSoundMode(void);
void OSSetSoundMode(uint32_t mode);
uint32_t OSGetProgressiveMode(void);
void OSSetProgressiveMode(uint32_t mode);
#endif

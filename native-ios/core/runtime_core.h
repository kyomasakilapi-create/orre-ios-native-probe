#ifndef ORRE_RUNTIME_CORE_H
#define ORRE_RUNTIME_CORE_H
#include "disc_reader.h"
#include "guest_access.h"
#define ORRE_EVENT_LIMIT 128
typedef uint64_t (*OrreClockNanoseconds)(void *context);
typedef void (*OrreEventFunction)(void *context, int32_t result, uint32_t token);
typedef struct { OrreEventFunction function; void *context; int32_t result; uint32_t token; } OrreRuntimeEvent;
typedef struct {
    OrreGuestWindow *window;
    uint64_t generation, start_ns, last_ns;
    OrreClockNanoseconds clock;
    void *clock_context;
    OrreRuntimeEvent events[ORRE_EVENT_LIMIT];
    size_t head, pending, dependents;
    int interrupts, polling, initialized, sound_mode, progressive_mode;
    void (*safepoint)(void *context);
    void *safepoint_context;
} OrreRuntime;
/* 同時実行は一つ。協調OSスレッドの実行権はos_threads側で制御する。
 * clock/contextとwindowはunbindまで保持する。callbackはpollを呼んだスタック上で動く。 */
int orre_runtime_bind(OrreRuntime *runtime, OrreGuestWindow *window, const OrreDiscBoot *boot,
                      OrreClockNanoseconds clock, void *context);
int orre_runtime_active(const OrreRuntime *runtime);
int orre_runtime_unbind(OrreRuntime *runtime);
int orre_runtime_enqueue(OrreRuntime *runtime, OrreEventFunction function, void *context, int32_t result, uint32_t token);
size_t orre_runtime_poll(OrreRuntime *runtime);
size_t orre_runtime_remove_events(OrreRuntime *runtime, OrreEventFunction function, void *context);
int orre_runtime_clear_events(OrreRuntime *runtime);
OrreRuntime *orre_runtime_current(void);
uint64_t orre_host_monotonic_ns(void *context);
void OSInit(void);
int64_t OSGetTime(void);
uint32_t OSGetTick(void);
int32_t OSDisableInterrupts(void);
int32_t OSEnableInterrupts(void);
int32_t OSRestoreInterrupts(int32_t level);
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

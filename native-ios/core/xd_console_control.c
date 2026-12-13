#include "xd_console_control.h"
#include "function_dispatch.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__APPLE__)
#include <sys/sysctl.h>
#include <sys/proc.h>
#include <unistd.h>
#endif

enum { RESET_CALLBACK=0, RESET_PRIORITY=4, RESET_NEXT=8, RESET_PREVIOUS=12, RESET_INFO_SIZE=16 };
enum { RESET_NONE, RESET_PREPARING, RESET_DISPATCH, RESET_READY, RESET_CONSUMED, RESET_FAILED };

static OrreRuntime *console(void) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime) abort();
    return runtime;
}

int32_t DBIsDebuggerPresent(void) {
#if defined(__APPLE__)
    struct kinfo_proc process = {0};
    size_t size = sizeof process;
    int selector[] = {CTL_KERN, KERN_PROC, KERN_PROC_PID, getpid()};
    return sysctl(selector, 4, &process, &size, NULL, 0) == 0 && size == sizeof process &&
           (process.kp_proc.p_flag & P_TRACED) != 0;
#elif defined(__linux__)
    FILE *status = fopen("/proc/self/status", "r");
    if (!status) return 0;
    char line[128];
    int result = 0;
    while (fgets(line, sizeof line, status)) {
        if (strncmp(line, "TracerPid:", 10)) continue;
        result = strtoul(line + 10, NULL, 10) != 0;
        break;
    }
    fclose(status);
    return result;
#else
    return 0;
#endif
}

int orre_console_reset_state(OrreRuntime *runtime, int pressed, uint32_t code) {
    if (!orre_runtime_active(runtime)) return 0;
    runtime->reset_button = !!pressed;
    runtime->reset_code = code;
    return 1;
}

uint32_t OSGetResetCode(void) { return console()->reset_code; }
int32_t OSGetResetButtonState(void) { return console()->reset_button; }

static unsigned char *reset_record(OrreRuntime *runtime, uint32_t address) {
    unsigned char *record = orre_guest_pointer(runtime->window, address, RESET_INFO_SIZE);
    if (!record) abort();
    return record;
}

void OSRegisterResetFunction(void *info) {
    OrreRuntime *runtime = console();
    uint32_t address;
    unsigned char *record = orre_guest_checked(runtime->window, info, RESET_INFO_SIZE, &address);
    if (!record) abort();
    uint32_t callback = orre_read_be32(record + RESET_CALLBACK);
    if (!callback) abort();
    (void)colo_fn_host(callback);
    uint32_t priority = orre_read_be32(record + RESET_PRIORITY);
    uint32_t next = runtime->reset_head, previous = 0;
    unsigned steps = 0;
    while (next) {
        if (++steps > 1024) abort();
        if (next == address) return;
        const unsigned char *candidate = reset_record(runtime, next);
        if (orre_read_be32(candidate + RESET_PRIORITY) > priority) break;
        previous = next;
        next = orre_read_be32(candidate + RESET_NEXT);
    }
    orre_write_be32(record + RESET_PREVIOUS, previous);
    orre_write_be32(record + RESET_NEXT, next);
    if (previous) orre_write_be32(reset_record(runtime, previous) + RESET_NEXT, address);
    else runtime->reset_head = address;
    if (next) orre_write_be32(reset_record(runtime, next) + RESET_PREVIOUS, address);
}

int orre_console_reset_callbacks(OrreRuntime *runtime, int final) {
    if (!orre_runtime_active(runtime)) return 0;
    uint32_t at = runtime->reset_head;
    uint32_t previous_priority = 0;
    int ready = 1;
    unsigned steps = 0;
    while (at) {
        if (++steps > 1024) abort();
        const unsigned char *record = reset_record(runtime, at);
        uint32_t priority = orre_read_be32(record + RESET_PRIORITY);
        if (!ready && priority != previous_priority) break;
        uint32_t callback = orre_read_be32(record + RESET_CALLBACK);
        if (!((int32_t (*)(int32_t))colo_fn_host(callback))(!!final)) ready = 0;
        previous_priority = priority;
        at = orre_read_be32(record + RESET_NEXT);
    }
    return ready;
}

static void prepare_reset(OrreRuntime *runtime) {
    if (runtime->reset_stage != RESET_PREPARING) return;
    runtime->reset_stage = RESET_DISPATCH;
    if (!orre_console_reset_callbacks(runtime, 0)) {
        runtime->reset_stage = RESET_PREPARING;
        return;
    }
    int saved = runtime->interrupts;
    runtime->interrupts = 0;
    int ready = orre_console_reset_callbacks(runtime, 1);
    runtime->interrupts = saved;
    runtime->reset_stage = ready ? RESET_READY : RESET_FAILED;
}

void OSResetSystem(int32_t mode, uint32_t code, int32_t force_menu) {
    OrreRuntime *runtime = console();
    if ((uint32_t)mode > ORRE_RESET_SHUTDOWN || runtime->reset_stage != RESET_NONE) return;
    int boot_menu = mode == ORRE_RESET_HOT && !!force_menu;
    runtime->reset_request = (OrreResetRequest){(uint32_t)mode, boot_menu ? 0 : code, boot_menu};
    runtime->reset_stage = RESET_PREPARING;
    prepare_reset(runtime);
}

int orre_console_take_reset(OrreRuntime *runtime, OrreResetRequest *request) {
    if (!orre_runtime_active(runtime) || !request || runtime->polling) return 0;
    prepare_reset(runtime);
    if (runtime->reset_stage == RESET_FAILED) return -1;
    if (runtime->reset_stage != RESET_READY) return 0;
    *request = runtime->reset_request;
    runtime->reset_stage = RESET_CONSUMED;
    return 1;
}

static uint32_t register_error_handler(OrreRuntime *runtime, uint32_t error, uint32_t handler, int variadic) {
    if (error >= sizeof runtime->error_handlers / sizeof runtime->error_handlers[0]) return 0;
    if (handler) (void)colo_fn_host(handler);
    uint32_t previous = runtime->error_handlers[error];
    runtime->error_handlers[error] = handler;
    const uint32_t bit = UINT32_C(1) << error;
    if (handler && variadic) runtime->variadic_error_handlers |= bit;
    else runtime->variadic_error_handlers &= ~bit;
    return previous;
}

uint32_t OSSetErrorHandler(uint32_t error, uint32_t handler) {
    return register_error_handler(console(), error, handler, 0);
}

void orre_gc6e01_set_error_handler(uint32_t error, const void *handler) {
    OrreRuntime *runtime = console();
    uint32_t address;
    if (!orre_guest_logical(runtime->window, handler, &address) || (address && address != UINT32_C(0x80006378))) abort();
    (void)register_error_handler(runtime, error, address, 1);
}

int orre_console_dispatch_error(OrreRuntime *runtime, uint16_t error, void *context, uint32_t status, uint32_t address) {
    if (!orre_runtime_active(runtime) || error >= sizeof runtime->error_handlers / sizeof runtime->error_handlers[0]) return 0;
    uint32_t callback = runtime->error_handlers[error];
    if (!callback) return 0;
    if (runtime->variadic_error_handlers & (UINT32_C(1) << error)) {
        // Apple ARM64 passes the last two arguments using the variadic convention.
        ((void (*)(uint32_t, void *, ...))colo_fn_host(callback))(error, context, status, address);
    } else {
        ((void (*)(uint16_t, void *, uint32_t, uint32_t))colo_fn_host(callback))(error, context, status, address);
    }
    return 1;
}

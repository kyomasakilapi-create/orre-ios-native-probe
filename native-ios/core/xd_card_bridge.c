#include "runtime_core.h"
#include "function_dispatch.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void DCFlushRangeNoSync(void *, uint32_t);
enum { CARD_BUSY = -1, CARD_NOCARD = -3, CARD_IO_ERROR = -5, CARD_FILE_INFO = 0x14, CARD_STAT_SIZE = 0x6c };

static uint32_t card_address_or_zero(const void *pointer, size_t size) {
    if (!pointer) return 0;
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t address;
    if (!runtime || !orre_guest_checked(runtime->window, pointer, size, &address)) abort();
    return address;
}

static int callback_available(void *callback, uint32_t *address) {
    *address = 0;
    if (!callback) return 1;
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime || runtime->pending == ORRE_EVENT_LIMIT ||
        !orre_guest_logical(runtime->window, callback, address)) return 0;
    (void)colo_fn_host(*address);
    return 1;
}

char *orre_rules_card_getenv(const char *name) {
    char *value = getenv(name);
    if (strcmp(name, "XDG_DATA_HOME") || (value && *value)) return value;
#ifdef __APPLE__
    static char application_support[360];
    const char *home = getenv("HOME");
    if (home && *home) {
        int length = snprintf(application_support, sizeof application_support, "%s/Library/Application Support", home);
        if (length > 0 && (size_t)length < sizeof application_support) return application_support;
    }
#endif
    return value;
}

typedef struct {
    void (*function)(void *);
    void *argument;
} CardCompletion;

static void card_complete(void *context, int32_t result, uint32_t token) {
    (void)result;
    (void)token;
    CardCompletion done = *(CardCompletion *)context;
    free(context);
    done.function(done.argument);
}

void orre_rules_card_defer(void (*function)(void *), void *argument) {
    CardCompletion *done = malloc(sizeof *done);
    if (!done) abort();
    *done = (CardCompletion){function, argument};
    if (!orre_runtime_enqueue(orre_runtime_current(), card_complete, done, 0, 0)) abort();
}

uint32_t orre_rules_card_call(uint32_t address, uint32_t channel, uint32_t result, uint32_t reserved_a, uint32_t reserved_b) {
    if (reserved_a || reserved_b) abort();
    ((void (*)(int32_t, int32_t))colo_fn_host(address))((int32_t)channel, (int32_t)result);
    return 0;
}

void orre_rules_card_invalidate(uint32_t address, uint32_t size) {
    OrreRuntime *runtime = orre_runtime_current();
    void *pointer = runtime ? orre_guest_pointer(runtime->window, address, size) : NULL;
    if (!pointer) abort();
    DCFlushRangeNoSync(pointer, size);
}

int32_t orre_rules_CARDProbeEx(int32_t, uint32_t, uint32_t);
int32_t orre_rules_CARDMountAsync(int32_t, uint32_t, uint32_t, uint32_t);
int32_t orre_rules_CARDUnmount(int32_t);
int32_t orre_rules_CARDCheckAsync(int32_t, uint32_t);
int32_t orre_rules_CARDFreeBlocks(int32_t, uint32_t, uint32_t);
int32_t orre_rules_CARDFastOpen(int32_t, int32_t, uint32_t);
int32_t orre_rules_CARDClose(uint32_t);
int32_t orre_rules_CARDReadAsync(uint32_t, uint32_t, int32_t, int32_t, uint32_t);
int32_t orre_rules_CARDGetStatus(int32_t, int32_t, uint32_t);
int32_t orre_rules_CARDGetResultCode(int32_t);
int32_t orre_rules_CARDGetSerialNo(int32_t, uint32_t);
int32_t orre_rules_CARDGetAttributes(int32_t, int32_t, uint32_t);

int32_t CARDProbeEx(int32_t channel, void *capacity, void *sector) {
    if (channel != 0) return CARD_NOCARD;
    return orre_rules_CARDProbeEx(channel, card_address_or_zero(capacity, 4), card_address_or_zero(sector, 4));
}

int32_t CARDMountAsync(int32_t channel, void *work, void *detach, void *callback) {
    // ファイル型カードは、ゲスト側の作業領域を保持せず、物理的に取り外せない。
    (void)work;
    (void)detach;
    uint32_t address;
    if (!callback_available(callback, &address)) return CARD_BUSY;
    return orre_rules_CARDMountAsync(channel, 0, 0, address);
}

int32_t CARDUnmount(int32_t channel) { return orre_rules_CARDUnmount(channel); }

int32_t CARDCheckAsync(int32_t channel, void *callback) {
    uint32_t address;
    if (!callback_available(callback, &address)) return CARD_BUSY;
    return orre_rules_CARDCheckAsync(channel, address);
}

int32_t CARDFreeBlocks(int32_t channel, void *bytes, void *files) {
    if (channel != 0) return CARD_NOCARD;
    return orre_rules_CARDFreeBlocks(channel, card_address_or_zero(bytes, 4), card_address_or_zero(files, 4));
}

int32_t CARDFastOpen(int32_t channel, int32_t file, void *info) {
    if (channel != 0) return CARD_NOCARD;
    if (!info) return CARD_IO_ERROR;
    return orre_rules_CARDFastOpen(channel, file, card_address_or_zero(info, CARD_FILE_INFO));
}

int32_t CARDClose(void *info) {
    if (!info) return CARD_IO_ERROR;
    return orre_rules_CARDClose(card_address_or_zero(info, CARD_FILE_INFO));
}

int32_t CARDReadAsync(void *info, void *buffer, int32_t length, int32_t offset, void *callback) {
    if (!info || !buffer || length < 0 || offset < 0) return CARD_IO_ERROR;
    uint32_t address;
    if (!callback_available(callback, &address)) return CARD_BUSY;
    return orre_rules_CARDReadAsync(card_address_or_zero(info, CARD_FILE_INFO),
                                   card_address_or_zero(buffer, (size_t)length), length, offset, address);
}

int32_t CARDGetStatus(int32_t channel, int32_t file, void *status) {
    if (channel != 0) return CARD_NOCARD;
    if (!status) return CARD_IO_ERROR;
    return orre_rules_CARDGetStatus(channel, file, card_address_or_zero(status, CARD_STAT_SIZE));
}

int32_t CARDGetResultCode(int32_t channel) { return orre_rules_CARDGetResultCode(channel); }

int32_t CARDGetSerialNo(int32_t channel, void *serial) {
    if (channel != 0) return CARD_NOCARD;
    return orre_rules_CARDGetSerialNo(channel, card_address_or_zero(serial, 8));
}

int32_t CARDGetAttributes(int32_t channel, int32_t file, void *attributes) {
    if (channel != 0) return CARD_NOCARD;
    return orre_rules_CARDGetAttributes(channel, file, card_address_or_zero(attributes, 1));
}

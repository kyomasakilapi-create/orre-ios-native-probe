#include "runtime_core.h"
#include <stdlib.h>

void savedataCreate(void *save, void *name);
void *savedataGetStatus(void *save, uint32_t field);

static void *optional_guest_pointer(uint32_t address) {
    if (!address) return NULL;
    OrreRuntime *runtime = orre_runtime_current();
    void *pointer = runtime ? orre_guest_pointer(runtime->window, address, 1) : NULL;
    if (!pointer) abort();
    return pointer;
}

void *orre_rules_online_memory(uint32_t address) {
    void *pointer = optional_guest_pointer(address);
    if (!pointer) abort();
    return pointer;
}

uint32_t orre_rules_online_savedata_status(uint32_t save, uint32_t field) {
    void *data = savedataGetStatus(optional_guest_pointer(save), field);
    if (!data) return 0;
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t address;
    // 固定版が一括で読み書きする XD のセーブ本体。
    size_t size = field == 0 ? 0x27fd0 : 1;
    if (!runtime || !orre_guest_checked(runtime->window, data, size, &address)) abort();
    return address;
}

void orre_rules_online_create_save(uint32_t save, uint32_t name) {
    savedataCreate(optional_guest_pointer(save), optional_guest_pointer(name));
}

uint32_t orre_rules_coop_create_save(uint32_t save, uint32_t name) {
    orre_rules_online_create_save(save, name);
    return orre_rules_online_savedata_status(save, 0);
}

uint64_t colo_time_ticks(void) {
    return orre_runtime_ticks(orre_runtime_current());
}

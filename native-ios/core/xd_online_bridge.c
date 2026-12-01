#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#include "runtime_core.h"
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>

void savedataCreate(void *save, void *name);
void *savedataGetStatus(void *save, uint32_t field);
void *GSthreadGetCurrentThread(void);
int32_t colo_netcoop_rand(void);
int32_t orre_rules_online_rand(void);
int32_t orre_rules_online_team_rand(void);
int orre_rules_online_title(void);

static int32_t draw_session_random(void *context, OrreBattleRandomStream stream) {
    (void)context;
    switch (stream) {
    case ORRE_BATTLE_RANDOM_COOP:
        return colo_netcoop_rand();
    case ORRE_BATTLE_RANDOM_VERSUS:
        return orre_rules_online_rand();
    case ORRE_BATTLE_RANDOM_TEAM_BUILD:
        return orre_rules_online_team_rand();
    }
    abort();
}

int colo_online_title(void) {
    orre_battle_set_random_source(draw_session_random, NULL);
    return orre_rules_online_title();
}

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

static uint32_t guest_address(const void *pointer, size_t size) {
    if (!pointer) return 0;
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t address;
    if (!runtime || !orre_guest_checked(runtime->window, pointer, size, &address)) abort();
    return address;
}

uint32_t orre_rules_online_savedata_status(uint32_t save, uint32_t field) {
    // 固定版が一括で読み書きする XD のセーブ本体。
    size_t size = field == 0 ? 0x27fd0 : 1;
    return guest_address(savedataGetStatus(optional_guest_pointer(save), field), size);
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

uint32_t orre_rules_coop_current_thread(void) {
    return guest_address(GSthreadGetCurrentThread(), 1);
}

static const char *online_code_symbol(uint64_t address) {
    Dl_info info;
    return dladdr((const void *)(uintptr_t)address, &info) && info.dli_saddr ? info.dli_sname : NULL;
}

int orre_rules_online_is_code(uint64_t address) {
    return online_code_symbol(address) != NULL;
}

void orre_rules_online_describe_code(uint64_t address, char *output, size_t capacity) {
    const char *name = online_code_symbol(address);
    snprintf(output, capacity, "%s", name ? name : "?");
}

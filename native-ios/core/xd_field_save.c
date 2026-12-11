#include "runtime_core.h"

uint32_t orre_xd_field_ready(void) {
    OrreRuntime *runtime = orre_runtime_current();
    const OrreXdFieldSave *save = runtime ? runtime->xd_field_save : NULL;
    return save && save->ready ? save->ready(save->context) : 0;
}

void orre_xd_field_captured(const void *data, uint32_t floor, uint32_t seed) {
    OrreRuntime *runtime = orre_runtime_current();
    const OrreXdFieldSave *save = runtime ? runtime->xd_field_save : NULL;
    if (!save || !save->captured) return;
    const void *checked = orre_guest_checked(runtime->window, data, ORRE_XD_FIELD_SAVE_BYTES, NULL);
    save->captured(save->context, checked, floor, seed);
}

uint32_t orre_xd_field_load(void *data) {
    OrreRuntime *runtime = orre_runtime_current();
    const OrreXdFieldSave *save = runtime ? runtime->xd_field_save : NULL;
    if (!save || !save->load) return 0;
    if (!data) return save->load(save->context, NULL);
    data = orre_guest_checked(runtime->window, data, ORRE_XD_FIELD_SAVE_BYTES, NULL);
    return data ? save->load(save->context, data) : 0;
}

uint32_t orre_xd_field_seed(void) {
    OrreRuntime *runtime = orre_runtime_current();
    const OrreXdFieldSave *save = runtime ? runtime->xd_field_save : NULL;
    return save && save->seed ? save->seed(save->context) : 0;
}

void orre_xd_field_status(uint32_t status) {
    OrreRuntime *runtime = orre_runtime_current();
    const OrreXdFieldSave *save = runtime ? runtime->xd_field_save : NULL;
    if (save && save->status) save->status(save->context, status);
}

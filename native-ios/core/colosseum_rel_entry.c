#include "colosseum_rel_runtime.h"
#include "runtime_core.h"
#include <stdlib.h>

void orre_gc6e01_rel_require_resource(void *resource, uint32_t size, uint32_t group, uint32_t handle) {
    OrreGc6e01RelRuntime *state = orre_gc6e01_rel_runtime_current();
    if (orre_gc6e01_rel_link_resource(state, resource, size, group, handle)) return;
    /* 原作の呼出し側は失敗結果を読まずprologへ進むため、ここで停止する。 */
    orre_xd_startup_diagnostic("GC6E01のRELを照合またはリンクできませんでした。");
    abort();
}

int32_t orre_gc6e01_rel_release_resource(void *resource, uint32_t group, uint32_t handle) {
    return orre_gc6e01_rel_unlink_resource(orre_gc6e01_rel_runtime_current(), resource, group, handle);
}

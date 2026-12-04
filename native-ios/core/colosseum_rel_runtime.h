#ifndef ORRE_COLOSSEUM_REL_RUNTIME_H
#define ORRE_COLOSSEUM_REL_RUNTIME_H

#include "colosseum_rel_layout.h"
#include "function_dispatch.h"

enum { ORRE_GC6E01_REL_LIMIT = 32 };

typedef struct {
    const OrreGc6e01RelLayout *layout;
    OrreFunctionEntry entries[3];
} OrreGc6e01RelModule;

typedef struct {
    OrreDispatchState *dispatch;
    uint64_t generation;
    const OrreGc6e01RelModule *modules;
    size_t count;
    uint32_t loaded;
    uint32_t imports[ORRE_GC6E01_REL_LIMIT];
} OrreGc6e01RelRuntime;

extern const OrreGc6e01RelModule orre_gc6e01_rel_modules[];
extern const size_t orre_gc6e01_rel_module_count;

/* stateをゼロ初期化し、生成済みの登録表はunbindまで保持する。 */
int orre_gc6e01_rel_runtime_bind(OrreGc6e01RelRuntime *state, OrreDispatchState *dispatch,
                                const OrreGc6e01RelModule *modules, size_t count);
/* 照合済みの画像とBSSを固定配置へ反映し、そのモジュールの静的入口を解禁する。 */
const OrreGc6e01RelLayout *orre_gc6e01_rel_load(OrreGc6e01RelRuntime *state, const void *image, size_t size,
                                             const OrreGc6e01DolRange *dol_ranges, size_t dol_range_count);
/* epilogは呼出し側がunloadの前に実行する。 */
int orre_gc6e01_rel_unload(OrreGc6e01RelRuntime *state, uint32_t id);
/* ゲーム終了後、残りの全モジュールを解放してからゲスト窓を閉じる。 */
int orre_gc6e01_rel_runtime_unbind(OrreGc6e01RelRuntime *state);

#endif

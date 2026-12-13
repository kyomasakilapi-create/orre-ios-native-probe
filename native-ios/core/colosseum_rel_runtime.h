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
    uint32_t address;
    uint32_t group, handle;
    uint32_t header[4];
} OrreGc6e01RelResource;

typedef struct {
    OrreDispatchState *dispatch;
    uint64_t generation;
    const OrreGc6e01RelModule *modules;
    size_t count;
    uint32_t loaded, closing;
    uint32_t imports[ORRE_GC6E01_REL_LIMIT];
    OrreGc6e01RelResource resources[ORRE_GC6E01_REL_LIMIT];
    OrreDiscDolMap dol;
} OrreGc6e01RelRuntime;

extern const OrreGc6e01RelModule orre_gc6e01_rel_modules[];
extern const size_t orre_gc6e01_rel_module_count;

/* stateをゼロ初期化し、生成済みの登録表はunbindまで保持する。 */
int orre_gc6e01_rel_runtime_bind(OrreGc6e01RelRuntime *state, OrreDispatchState *dispatch,
                                const OrreGc6e01RelModule *modules, size_t count, const OrreDiscDolMap *dol);
/* 照合済みの画像とBSSを固定配置へ反映し、そのモジュールの静的入口を解禁する。 */
const OrreGc6e01RelLayout *orre_gc6e01_rel_load(OrreGc6e01RelRuntime *state, const void *image, size_t size,
                                             const OrreGc6e01DolRange *dol_ranges, size_t dol_range_count);
/* GSresのアドレスを維持し、ヘッダーから固定配置の節表とAOT入口を参照できるようにする。 */
int orre_gc6e01_rel_link_resource(OrreGc6e01RelRuntime *state, void *resource, size_t size,
                                 uint32_t group, uint32_t handle);
/* 依存がなくなったモジュールのepilogを実行し、GSresのヘッダーを未リンク状態に戻す。 */
int orre_gc6e01_rel_unlink_resource(OrreGc6e01RelRuntime *state, void *resource, uint32_t group, uint32_t handle);
OrreGc6e01RelRuntime *orre_gc6e01_rel_runtime_current(void);
void orre_gc6e01_rel_require_resource(void *resource, uint32_t size, uint32_t group, uint32_t handle);
int32_t orre_gc6e01_rel_release_resource(void *resource, uint32_t group, uint32_t handle);
/* epilogは呼出し側がunloadの前に実行する。 */
int orre_gc6e01_rel_unload(OrreGc6e01RelRuntime *state, uint32_t id);
/* ゲーム終了後、残りの全モジュールを解放してからゲスト窓を閉じる。 */
int orre_gc6e01_rel_runtime_unbind(OrreGc6e01RelRuntime *state);

#endif

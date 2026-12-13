#ifndef ORRE_COLOSSEUM_DRAW_DONE_H
#define ORRE_COLOSSEUM_DRAW_DONE_H

#ifdef __cplusplus
extern "C" {
#endif

#include "function_dispatch.h"
#include "runtime_core.h"

/* 描画部とディスパッチの準備後、FIFOを消費するゲスト実行スレッドで呼ぶ。
 * interrupt_contextにはOSコンテキスト専用のゲスト領域を割り当てる。
 * FIFO・描画部・ディスパッチを片付ける前に解除する。 */
int orre_gc6e01_draw_done_bind(OrreRuntime *runtime, const OrreDispatchState *dispatch, void *interrupt_context);
int orre_gc6e01_draw_done_unbind(OrreRuntime *runtime);
int orre_gc6e01_draw_done_callback(const void *guest_callback);

/* 現在のセッションの発行連番。0は未発行。 */
uint64_t orre_gc6e01_draw_done_issue(void);
/* 発行済みの連番が完了なら1、待機中なら0、失敗または無効なら-1。 */
int orre_gc6e01_draw_done_status(uint64_t sequence);

#ifdef __cplusplus
}
#endif
#endif

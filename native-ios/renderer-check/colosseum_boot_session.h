#ifndef ORRE_COLOSSEUM_BOOT_SESSION_H
#define ORRE_COLOSSEUM_BOOT_SESSION_H
#ifdef __cplusplus
extern "C" {
#endif

#include "colosseum_rel_runtime.h"
#include "dvd_services.h"
#include "xd_fifo.h"

typedef struct {
    OrreRuntime *runtime;
    OrreDispatchState *dispatch;
    OrreGc6e01RelRuntime rel;
    OrreDvd dvd;
    int draw_done_bound;
} OrreGc6e01BootSession;

/* ゼロ初期化したsessionを描画所有スレッドで使用する。readerから配置したDOLのmapと、
 * 同じ窓の準備済みアリーナ・FIFO・GC6E01追加領域を渡す。全て解除まで保持する。
 * draw_interrupt_contextには描画割り込み用の独立したゲスト領域を渡す。
 * 診断モードと通知先がある場合、未登録の間接呼出しを終了前に通知する。
 * 成功後のdispatchを追加サービスへ渡す。原作の初期化・入口は実行しない。
 * bindが失敗した場合もunbindで後始末を確認してから所有側の資源を解放する。 */
int orre_gc6e01_boot_session_bind(OrreGc6e01BootSession *session, OrreRuntime *runtime, OrreXdFifo *fifo,
                                  OrreDiscReader *reader, const OrreDiscDolMap *dol, const OrreExtraState *extra,
                                  void *draw_interrupt_context);
/* 原作と追加サービスを止めた後、FIFOやゲスト窓の破棄前に呼ぶ。失敗時はsessionを保持する。 */
int orre_gc6e01_boot_session_unbind(OrreGc6e01BootSession *session);

#ifdef __cplusplus
}
#endif
#endif

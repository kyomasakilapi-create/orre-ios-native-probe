#ifndef ORRE_COLOSSEUM_BOOT_SESSION_H
#define ORRE_COLOSSEUM_BOOT_SESSION_H
#ifdef __cplusplus
extern "C" {
#endif

#include "colosseum_rel_runtime.h"
#include "dvd_services.h"
#include "os_threads.h"
#include "video.h"
#include "xd_fifo.h"

typedef struct {
    void *queue;
    void *interrupt_context;
    int dtv;
    OrreVideoPresent present;
    void *present_context;
} OrreGc6e01BootVideo;

typedef struct {
    OrreRuntime *runtime;
    OrreDispatchState *dispatch;
    OrreGc6e01RelRuntime rel;
    OrreDvd dvd;
    OrreVideo *video;
    int draw_done_bound;
} OrreGc6e01BootSession;

/* ゼロ初期化したsessionを描画所有スレッドで使用する。readerから配置したDOLのmapと、
 * 同じ窓の準備済みアリーナ・FIFO・GC6E01追加領域を渡す。全て解除まで保持する。
 * videoの待機キューは8バイト。videoと描画の割り込みコンテキストはそれぞれ
 * ORRE_CONTEXT_SIZEバイト。互いに重ならないゲスト領域を保持する。
 * 表示コールバックの文脈は解除まで保持する。VIの初期化とコールバック登録は原作から行う。
 * 診断モードと通知先がある場合、未登録の間接呼出しを終了前に通知する。
 * 成功後のdispatchを追加サービスへ渡す。原作の初期化・入口は実行しない。
 * bindが失敗した場合もunbindで後始末を確認してから所有側の資源を解放する。 */
int orre_gc6e01_boot_session_bind(OrreGc6e01BootSession *session, OrreRuntime *runtime, OrreXdFifo *fifo,
                                  OrreDiscReader *reader, const OrreDiscDolMap *dol, const OrreExtraState *extra,
                                  const OrreGc6e01BootVideo *video, void *draw_interrupt_context);
/* 呼出側が所有する関数表を使う。全表をリンクに含めないサービス単体の検査にも使える。 */
int orre_gc6e01_boot_session_bind_with_functions(
    OrreGc6e01BootSession *session, OrreRuntime *runtime, OrreXdFifo *fifo, OrreDiscReader *reader,
    const OrreDiscDolMap *dol, const OrreExtraState *extra, const OrreGc6e01BootVideo *video,
    void *draw_interrupt_context, const OrreFunctionEntry *functions, size_t function_count);
/* OS・描画・音声を準備したゲスト所有者が、固定版の入口をゲストスタックで一度呼ぶ。 */
int orre_gc6e01_boot_session_call(OrreGc6e01BootSession *session, OrreThreads *threads, OrreExtraState *extra,
                                  int32_t *exit_code, char *error, size_t capacity);
/* 原作と追加サービスを止めた後、FIFOやゲスト窓の破棄前に呼ぶ。
 * VI待機中のスレッドが残っている場合は解除を拒否する。失敗時はsessionを保持する。 */
int orre_gc6e01_boot_session_unbind(OrreGc6e01BootSession *session);

#ifdef __cplusplus
}
#endif
#endif

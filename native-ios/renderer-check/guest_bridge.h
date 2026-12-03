#ifndef ORRE_RENDERER_GUEST_BRIDGE_H
#define ORRE_RENDERER_GUEST_BRIDGE_H
#ifdef __cplusplus
extern "C" {
#endif
#include "guest_window.h"
/* 画面の所有スレッドで取得/解放する。保持中はguest_window_closeを拒否する。 */
int orre_renderer_memory_acquire(OrreGuestWindow *window);
int orre_renderer_memory_release(void);
int orre_renderer_memory_active(void);
/* 所有スレッドが設定する。協調実行中の借用は、この検査で実行権を持つスレッドに限る。 */
int orre_renderer_memory_set_execution_check(int (*has_execution)(const void *), const void *context);
OrreGuestWindow *orre_renderer_memory_window(void);
#ifdef __cplusplus
}
#endif
#endif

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
/* 同じ所有スレッドでだけ借用する。保持中の範囲検査用。 */
OrreGuestWindow *orre_renderer_memory_window(void);
#ifdef __cplusplus
}
#endif
#endif

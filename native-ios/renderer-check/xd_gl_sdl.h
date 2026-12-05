#ifndef ORRE_XD_GL_SDL_H
#define ORRE_XD_GL_SDL_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct OrreXdGlSdl OrreXdGlSdl;

typedef enum {
    ORRE_XD_GL_SDL_ERROR = -1,
    ORRE_XD_GL_SDL_SKIPPED = 0,
    ORRE_XD_GL_SDL_PRESENTED = 1
} OrreXdGlSdlPresent;

/* SDLの映像スレッドで開く。Windows実行時はGLを描画専用スレッドへ渡す。
 * ハンドルとSDLのイベントは開いたスレッドで管理する。
 * エラー時は出力を変更しない。 */
int orre_xd_gl_sdl_open(OrreXdGlSdl **output, const char *title, int width, int height,
                        char *error, size_t capacity);
/* VIが選んだXFBのホストポインターを渡す。描画面が空ならSKIPPED。
 * Windows実行時は、XFBが未登録ならSKIPPED、ゲームの実行権を持つスレッドからも呼べる。 */
OrreXdGlSdlPresent orre_xd_gl_sdl_present(OrreXdGlSdl *renderer, const void *xfb,
                                         char *error, size_t capacity);
/* VIが黒を指定している間の表示。XFBの登録は要求しない。 */
OrreXdGlSdlPresent orre_xd_gl_sdl_present_black(OrreXdGlSdl *renderer, char *error, size_t capacity);
/* 所有スレッドでGX利用を停止してから閉じる。成功時にハンドルを空にする。 */
int orre_xd_gl_sdl_close(OrreXdGlSdl **renderer, char *error, size_t capacity);

#ifdef __cplusplus
}
#endif

#endif

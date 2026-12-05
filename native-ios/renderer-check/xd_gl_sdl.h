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

/* SDLの映像スレッドで開き、GXとGLコンテキストを同じスレッドで排他的に使う。
 * ハンドルはこのスレッドで管理する。呼出元はイベント処理とVIの黒表示を担当する。
 * エラー時は出力を変更しない。 */
int orre_xd_gl_sdl_open(OrreXdGlSdl **output, const char *title, int width, int height,
                        char *error, size_t capacity);
/* VIが選んだXFBのホストポインターを、GXCopyDispの宛先と同じ値で渡す。
 * 最小化などで描画面が空ならSKIPPED、XFBが未登録ならERRORを返す。 */
OrreXdGlSdlPresent orre_xd_gl_sdl_present(OrreXdGlSdl *renderer, const void *xfb,
                                         char *error, size_t capacity);
/* 所有スレッドでGX利用を停止してから閉じる。成功時にハンドルを空にする。 */
int orre_xd_gl_sdl_close(OrreXdGlSdl **renderer, char *error, size_t capacity);

#ifdef __cplusplus
}
#endif

#endif

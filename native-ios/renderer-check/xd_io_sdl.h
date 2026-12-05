#ifndef ORRE_XD_IO_SDL_H
#define ORRE_XD_IO_SDL_H

#ifdef __cplusplus
extern "C" {
#endif

#include "xd_ai.h"
#include "xd_pad.h"

/* 出力の構造体はゼロ初期化して渡す。成功後の解放はdisposeを使う。
 * SDKへのbind成功後はruntimeが解放を担当する。失敗時は出力を変更しない。 */
int orre_xd_pad_sdl_open(OrrePadBackend *output, char *error, size_t capacity);
int orre_xd_audio_sdl_open(OrreAudioOutput *output, char *error, size_t capacity);

/* SDLのイベントを処理した同じスレッドで、PADの状態を更新する。
 * runtimeがPADを解放する前に更新を止める。 */
void orre_xd_pad_sdl_update(void *backend_context);

#ifdef __cplusplus
}
#endif

#endif

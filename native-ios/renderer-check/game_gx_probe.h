#ifndef ORRE_GAME_GX_PROBE_H
#define ORRE_GAME_GX_PROBE_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* rgbaは64*64*4バイト。原作初期化→GX/FIFO/TEV→Metalで描いた合成画像。 */
int orre_game_gx_test(const char *directory,unsigned char *rgba,size_t bytes,char *message,size_t capacity);
#ifdef __cplusplus
}
#endif
#endif
